#include "planet_sandbox/project.h"
#include "planet_sandbox/solar_system.h"
#include "planet_sandbox/sculpt.h"
#include "planet_sandbox/numerical_diagnostics.h"

#include <nlohmann/json.hpp>

#include <cctype>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace planet_sandbox {
namespace {

WorldVec3 parse_world_vector(const nlohmann::json& value) {
    if (!value.is_array() || (value.size() != 2 && value.size() != 3)) {
        throw std::invalid_argument("World vectors must be [x, y] or [x, y, z] arrays");
    }
    return {value.at(0).get<double>(), value.at(1).get<double>(),
            value.size() == 3 ? value.at(2).get<double>() : 0.0};
}

nlohmann::json write_world_vector(WorldVec3 value, bool extended_schema) {
    if (extended_schema) return {value.x, value.y, value.z};
    return {value.x, value.y};
}

bool requires_extended_schema(const Project& project) {
    if (project.units != SimulationUnits::Teaching || project.epoch_jd != 2451545.0 || project.flexible_catalog ||
        project.duration_days > 0 || project.gravitational_constant != 1.0) {
        return true;
    }
    for (const auto& body : project.bodies) {
        if (body.position.z != 0.0 || body.velocity.z != 0.0 || !body.parent_id.empty() ||
            body.physical_radius != 0.0 || body.rotation_period != 0.0 ||
            body.axial_tilt_degrees != 0.0 || body.spin_phase_degrees != 0.0 ||
            (!project.solar_system && body.display_radius != 0.0)) return true;
    }
    if (project.experiment) {
        for (const auto& impulse : project.experiment->impulses) if (impulse.delta.z != 0.0) return true;
    }
    return false;
}

bool finite(WorldVec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool valid_color(const std::string& color) {
    if (color.size() != 7 || color[0] != '#') return false;
    for (std::size_t i = 1; i < color.size(); ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(color[i]))) return false;
    }
    return true;
}

} // namespace

Project read_project(std::istream& input) {
    nlohmann::json document;
    input >> document;
    const auto schema = document.value("schema_version", nlohmann::json(1));
    if (!schema.is_number_integer() || (schema != 1 && schema != 2)) {
        throw std::invalid_argument("Unsupported project schema version");
    }
    const bool extended_schema = schema == 2;
    Project project;
    if(document.contains("integrator")) {
        const auto& settings=document.at("integrator");
        const auto kind=settings.value("kind", "ias15");
        if(kind=="whfast")project.integrator.kind=IntegratorKind::WHFast;
        else if(kind!="ias15")throw std::invalid_argument("Unknown integrator: "+kind);
        project.integrator.timestep=settings.value("timestep",project.integrator.timestep);
        project.integrator.tolerance=settings.value("tolerance",project.integrator.tolerance);
    }
    project.mission_id=document.value("mission_id", "");
    project.mission_playhead=document.value("mission_playhead", 0.0);
    project.duration_days = document.value("duration_days", 0.0);
    project.gravitational_constant = document.value("gravitational_constant", 1.0);
    if (extended_schema) {
        const std::string units = document.value("units", "teaching");
        if (units == "astronomical") project.units = SimulationUnits::Astronomical;
        else if (units != "teaching") throw std::invalid_argument("Unknown simulation units: " + units);
        project.epoch_jd = document.value("epoch_jd", project.epoch_jd);
        project.flexible_catalog = document.value("flexible_catalog", false);
    }
    const std::string type = document.value("type", "sandbox");
    if (type != "sandbox" && type != "solar-system") {
        throw std::invalid_argument("Unknown project type: " + type);
    }
    project.solar_system = type == "solar-system";
    if (project.duration_days > 0) {
        project.epoch_jd = document.value("epoch_jd", 0.0);
        project.units = SimulationUnits::Astronomical;
    }
    project.view_extent = document.value("view_extent", 5.0);
    project.display_scale = document.value("display_scale", 2.0);
    const bool fixed_solar = project.solar_system && !project.flexible_catalog;
    const auto& bodies = document.at("bodies");
    if (!bodies.is_array()) throw std::invalid_argument("Project bodies must be an array");
    for (const auto& item : bodies) {
        BodySpec body;
        body.id = item.at("id").get<std::string>();
        body.name = item.value("name", body.id);
        body.mass = item.at("mass").get<double>();
        body.test_particle = item.value("test_particle", false);
        body.radius = item.at("radius").get<double>();
        body.position = parse_world_vector(item.at("position"));
        body.velocity = parse_world_vector(item.at("velocity"));
        if (extended_schema) {
            body.parent_id = item.value("parent_id", "");
            body.physical_radius = item.value("physical_radius", 0.0);
            body.rotation_period = item.value("rotation_period", 0.0);
            body.axial_tilt_degrees = item.value("axial_tilt_degrees", 0.0);
            body.spin_phase_degrees = item.value("spin_phase_degrees", 0.0);
        }
        if (fixed_solar) body.display_radius = item.at("display_radius").get<double>();
        else if (extended_schema) body.display_radius = item.value("display_radius", 0.0);
        if (project.solar_system || project.flexible_catalog) {
            body.kind = parse_body_kind(fixed_solar ? item.at("kind").get<std::string>() : item.value("kind", "custom"));
            body.design = baseline_design(body.kind);
            if (item.contains("overrides")) {
                const auto& design = item.at("overrides");
                if (design.contains("sculpt_visible")) {
                    body.design.sculpt_visible = design.at("sculpt_visible").get<std::vector<float>>();
                }
                if (design.contains("sculpt_radar")) {
                    body.design.sculpt_radar = design.at("sculpt_radar").get<std::vector<float>>();
                }
                body.design.relief = design.value("relief", body.design.relief);
                body.design.crater_depth = design.value("crater_depth", body.design.crater_depth);
                body.design.radar_relief = design.value("radar_relief", body.design.radar_relief);
                body.design.belt_relief = design.value("belt_relief", body.design.belt_relief);
                body.design.storm_relief = design.value("storm_relief", body.design.storm_relief);
                body.design.color_shift = design.value("color_shift", body.design.color_shift);
                body.design.cloud_opacity = design.value("cloud_opacity", body.design.cloud_opacity);
                body.design.dust_opacity = design.value("dust_opacity", body.design.dust_opacity);
                body.design.ice_extent = design.value("ice_extent", body.design.ice_extent);
                body.design.band_contrast = design.value("band_contrast", body.design.band_contrast);
                body.design.storm_scale = design.value("storm_scale", body.design.storm_scale);
                body.design.ring_width = design.value("ring_width", body.design.ring_width);
                body.design.granulation = design.value("granulation", body.design.granulation);
                body.design.sunspot_strength = design.value("sunspot_strength", body.design.sunspot_strength);
                body.design.cassini_gap = design.value("cassini_gap", body.design.cassini_gap);
                body.design.axis_tilt_offset = design.value("axis_tilt_offset", body.design.axis_tilt_offset);
                body.design.granule_scale = design.value("granule_scale", body.design.granule_scale);
                body.design.cloud_motion = design.value("cloud_motion", body.design.cloud_motion);
                body.design.ring_tilt_offset = design.value("ring_tilt_offset", body.design.ring_tilt_offset);
                body.design.surface_detail = design.value("surface_detail", body.design.surface_detail);
                body.design.surface_roughness = design.value("surface_roughness", body.design.surface_roughness);
                body.design.atmosphere_density = design.value("atmosphere_density", body.design.atmosphere_density);
                body.design.cloud_altitude = design.value("cloud_altitude", body.design.cloud_altitude);
                body.design.cloud_shadow = design.value("cloud_shadow", body.design.cloud_shadow);
                body.design.band_warp = design.value("band_warp", body.design.band_warp);
                body.design.storm_longitude = design.value("storm_longitude", body.design.storm_longitude);
                body.design.storm_latitude = design.value("storm_latitude", body.design.storm_latitude);
                body.design.storm_aspect = design.value("storm_aspect", body.design.storm_aspect);
                // Existing projects preserve the previous global warp until opted in.
                body.design.storm_influence = design.value("storm_influence", 0.0);
            }
        }
        if (item.contains("appearance")) {
            const auto& appearance = item.at("appearance");
            body.appearance.seed = appearance.value("seed", 1u);
            body.appearance.primary = appearance.value("primary", body.appearance.primary);
            body.appearance.secondary = appearance.value("secondary", body.appearance.secondary);
            body.appearance.bands = appearance.value("bands", body.appearance.bands);
            body.appearance.terrain = appearance.value("terrain", body.appearance.terrain);
            body.appearance.clouds = appearance.value("clouds", body.appearance.clouds);
            body.appearance.ring_width = appearance.value("ring_width", body.appearance.ring_width);
        }
        project.bodies.push_back(std::move(body));
    }
    // Dated fixed-catalog files written before extended schema omitted explicit parents.
    if(project.duration_days>0 && fixed_solar) {
        for(auto& body:project.bodies)
            if(body.kind!=BodyKind::Sun && body.parent_id.empty())body.parent_id="sun";
    }
    if(document.contains("experiment")) {
        const auto& run=document.at("experiment");ExperimentRun experiment;
        const auto& version = run.at("version");
        if (!version.is_number_integer() || version != 1) throw std::invalid_argument("Unsupported experiment version");
        experiment.playhead=run.at("playhead").get<double>();
        const auto& impulses = run.at("impulses");
        if (!impulses.is_array()) throw std::invalid_argument("Experiment impulses must be an array");
        for(const auto& item:impulses)
            experiment.impulses.push_back({item.at("time").get<double>(),item.at("body").get<std::string>(),
                                           parse_world_vector(item.at("delta"))});
        project.experiment=std::move(experiment);
    }
    validate_project(project);
    return project;
}

void write_project(std::ostream& output, const Project& project) {
    validate_project(project);
    const bool extended_schema = requires_extended_schema(project);
    nlohmann::json document = {
        {"type", project.solar_system ? "solar-system" : "sandbox"},
        {"view_extent", project.view_extent},
        {"display_scale", project.display_scale},
        {"epoch_jd", project.epoch_jd},
        {"duration_days", project.duration_days},
        {"gravitational_constant", project.gravitational_constant},
        {"bodies", nlohmann::json::array()}
    };
    document["integrator"]={{"kind",project.integrator.kind==IntegratorKind::WHFast?"whfast":"ias15"},
                             {"timestep",project.integrator.timestep},{"tolerance",project.integrator.tolerance}};
    if(!project.mission_id.empty()) {
        document["mission_id"]=project.mission_id;
        document["mission_playhead"]=project.mission_playhead;
    }
    if (extended_schema) {
        document["schema_version"] = 2;
        document["units"] = project.units == SimulationUnits::Astronomical ? "astronomical" : "teaching";
        document["epoch_jd"] = project.epoch_jd;
        document["flexible_catalog"] = project.flexible_catalog;
    }
    for (const auto& body : project.bodies) {
        const auto& a = body.appearance;
        nlohmann::json item = {
            {"id", body.id}, {"name", body.name}, {"mass", body.mass}, {"radius", body.radius},
            {"position", write_world_vector(body.position, extended_schema)},
            {"velocity", write_world_vector(body.velocity, extended_schema)}
        };
        if(body.test_particle)item["test_particle"]=true;
        if (extended_schema) {
            if (!body.parent_id.empty()) item["parent_id"] = body.parent_id;
            if (body.physical_radius != 0.0) item["physical_radius"] = body.physical_radius;
            if (body.rotation_period != 0.0) item["rotation_period"] = body.rotation_period;
            if (body.axial_tilt_degrees != 0.0) item["axial_tilt_degrees"] = body.axial_tilt_degrees;
            if (body.spin_phase_degrees != 0.0) item["spin_phase_degrees"] = body.spin_phase_degrees;
            if (body.display_radius != 0.0) item["display_radius"] = body.display_radius;
        }
        if (!project.solar_system || body.kind == BodyKind::Custom) {
            item["appearance"] = {
                {"seed", a.seed}, {"primary", a.primary}, {"secondary", a.secondary},
                {"bands", a.bands}, {"terrain", a.terrain}, {"clouds", a.clouds},
                {"ring_width", a.ring_width}
            };
        }
        if (project.solar_system || project.flexible_catalog) {
            item["kind"] = body_kind_id(body.kind);
            item["display_radius"] = body.display_radius;
            item["overrides"] = {
                {"relief", body.design.relief}, {"crater_depth", body.design.crater_depth},
                {"radar_relief", body.design.radar_relief},
                {"belt_relief", body.design.belt_relief},
                {"storm_relief", body.design.storm_relief},
                {"color_shift", body.design.color_shift},
                {"cloud_opacity", body.design.cloud_opacity}, {"dust_opacity", body.design.dust_opacity},
                {"ice_extent", body.design.ice_extent}, {"band_contrast", body.design.band_contrast},
                {"storm_scale", body.design.storm_scale}, {"ring_width", body.design.ring_width},
                {"granulation", body.design.granulation},
                {"sunspot_strength", body.design.sunspot_strength},
                {"cassini_gap", body.design.cassini_gap},
                {"axis_tilt_offset", body.design.axis_tilt_offset},
                {"granule_scale", body.design.granule_scale},
                {"cloud_motion", body.design.cloud_motion},
                {"ring_tilt_offset", body.design.ring_tilt_offset},
                {"surface_detail", body.design.surface_detail},
                {"surface_roughness", body.design.surface_roughness},
                {"atmosphere_density", body.design.atmosphere_density},
                {"cloud_altitude", body.design.cloud_altitude},
                {"cloud_shadow", body.design.cloud_shadow},
                {"band_warp", body.design.band_warp},
                {"storm_longitude", body.design.storm_longitude},
                {"storm_latitude", body.design.storm_latitude},
                {"storm_aspect", body.design.storm_aspect},
                {"storm_influence", body.design.storm_influence}
            };
            if (!body.design.sculpt_visible.empty()) {
                item["overrides"]["sculpt_visible"] = body.design.sculpt_visible;
            }
            if (!body.design.sculpt_radar.empty()) {
                item["overrides"]["sculpt_radar"] = body.design.sculpt_radar;
            }
        }
        document["bodies"].push_back(std::move(item));
    }
    if(project.experiment) {
        const auto& run=*project.experiment;
        document["experiment"]={{"version",run.version},{"playhead",run.playhead},{"impulses",nlohmann::json::array()}};
        for(const auto& impulse:run.impulses)
            document["experiment"]["impulses"].push_back({{"time",impulse.time},{"body",impulse.body},
                {"delta",write_world_vector(impulse.delta,extended_schema)}});
    }
    output << document.dump(2) << '\n';
    if (!output) throw std::runtime_error("Could not write project JSON");
}

void validate_project(const Project& project) {
    if((project.integrator.kind!=IntegratorKind::IAS15&&project.integrator.kind!=IntegratorKind::WHFast)||
       !std::isfinite(project.integrator.timestep)||project.integrator.timestep<=0||project.integrator.timestep>100000||
       !std::isfinite(project.integrator.tolerance)||project.integrator.tolerance<=0||project.integrator.tolerance>.1)
        throw std::invalid_argument("Invalid integrator timestep or tolerance");
    if(!project.mission_id.empty()&&project.mission_id!="orbit-change"&&project.mission_id!="mars-approach"&&project.mission_id!="jupiter-flyby")
        throw std::invalid_argument("Unknown experiment mission");
    if(!std::isfinite(project.mission_playhead)||project.mission_playhead<0||project.mission_playhead>simulation_time_limit(project)||
       (project.mission_id.empty()&&project.mission_playhead!=0))
        throw std::invalid_argument("Invalid mission playhead");
    const std::size_t max_bodies = project.flexible_catalog ? 64 : 32;
    if (project.bodies.empty() || project.bodies.size() > max_bodies) {
        throw std::invalid_argument("Project must contain between 1 and " + std::to_string(max_bodies) + " bodies");
    }
    if (project.units != SimulationUnits::Teaching && project.units != SimulationUnits::Astronomical) {
        throw std::invalid_argument("Unknown simulation units");
    }
    if (!std::isfinite(project.epoch_jd)) throw std::invalid_argument("Epoch must be finite");
    if (!std::isfinite(project.duration_days) || project.duration_days < 0 || project.duration_days > 365 ||
        !std::isfinite(project.gravitational_constant) || project.gravitational_constant <= 0 ||
        (project.duration_days > 0 && project.epoch_jd <= 0)) {
        throw std::invalid_argument("Invalid dated trajectory duration, epoch or gravitational constant");
    }
    if (!std::isfinite(project.view_extent) || project.view_extent <= 0 ||
        !std::isfinite(project.display_scale) || project.display_scale <= 0) {
        throw std::invalid_argument("View extent and display scale must be positive finite numbers");
    }
    if(project.experiment) {
        const auto& run=*project.experiment;
        if(run.version!=1||!std::isfinite(run.playhead)||run.playhead<0||run.playhead>simulation_time_limit(project)||run.impulses.empty()||run.impulses.size()>1024)
            throw std::invalid_argument("Invalid experiment version, playhead or event count");
        double previous=0;
        for(const auto& impulse:run.impulses) {
            if(!std::isfinite(impulse.time)||impulse.time<previous||impulse.time>simulation_time_limit(project)||
               !finite(impulse.delta)||std::hypot(impulse.delta.x,impulse.delta.y,impulse.delta.z)>10000||
               std::none_of(project.bodies.begin(),project.bodies.end(),[&](const auto& b){return b.id==impulse.body;}))
                throw std::invalid_argument("Invalid experiment impulse");
            previous=impulse.time;
            if(!project.mission_id.empty() && std::none_of(project.bodies.begin(),project.bodies.end(),[&](const auto& b){
                return b.id==impulse.body && b.test_particle;
            }))throw std::invalid_argument("Mission velocity changes must target a probe");
        }
    }
    const bool fixed_solar = project.solar_system && !project.flexible_catalog;
    if (fixed_solar && project.bodies.size() != 9) {
        throw std::invalid_argument("Solar system must contain the Sun and eight planets");
    }
    std::map<std::string, std::string> parents;
    for (std::size_t index = 0; index < project.bodies.size(); ++index) {
        const auto& body = project.bodies[index];
        if (body.id.empty() || body.id.find('\0') != std::string::npos || body.name.empty() ||
            !parents.emplace(body.id, body.parent_id).second) {
            throw std::invalid_argument("Body IDs must be unique and names cannot be empty");
        }
        if (!std::isfinite(body.mass) || body.mass < 0 || (body.mass==0&&!body.test_particle) ||
            (body.test_particle&&body.mass!=0) || !std::isfinite(body.radius) || body.radius <= 0 ||
            !finite(body.position) || !finite(body.velocity)) {
            throw std::invalid_argument("Bodies need positive mass or an explicit zero-mass probe; radius must be positive and state finite");
        }
        if (!std::isfinite(body.physical_radius) || body.physical_radius < 0.0 ||
            !std::isfinite(body.display_radius) || body.display_radius < 0.0 ||
            !std::isfinite(body.rotation_period) || !std::isfinite(body.axial_tilt_degrees) ||
            std::abs(body.axial_tilt_degrees) > 180.0 || !std::isfinite(body.spin_phase_degrees)) {
            throw std::invalid_argument("Invalid body radius or rotation controls");
        }
        if (fixed_solar) {
            const BodyKind expected = solar_body_kind(index);
            if (body.kind != expected || body.id != body_kind_id(expected) || body.name != solar_body_name(index) ||
                body.display_radius <= 0.0) {
                throw std::invalid_argument("Invalid fixed body identity or display radius");
            }
        }
        if (project.solar_system || project.flexible_catalog) {
            if (body.kind != BodyKind::Custom && std::string(body_kind_id(body.kind)) == "custom") {
                throw std::invalid_argument("Unknown body kind");
            }
            const DesignOverrides& d = body.design;
            const auto valid_sculpt_map = [](const std::vector<float>& map) {
                if (map.empty()) return true;
                if (map.size() != static_cast<std::size_t>(sculpt_columns * sculpt_rows)) return false;
                for (float value : map) {
                    if (!std::isfinite(value) || value < -0.08f || value > 0.08f) return false;
                }
                for (int col = 1; col < sculpt_columns; ++col) {
                    if (map[col] != map[0] ||
                        map[(sculpt_rows - 1) * sculpt_columns + col] !=
                            map[(sculpt_rows - 1) * sculpt_columns]) return false;
                }
                return true;
            };
            if (!valid_sculpt_map(d.sculpt_visible) || !valid_sculpt_map(d.sculpt_radar) ||
                (body.kind != BodyKind::Venus && !d.sculpt_radar.empty()) ||
                !std::isfinite(d.relief) || d.relief < 0.0 || d.relief > 4.0 ||
                !std::isfinite(d.crater_depth) || d.crater_depth < 0.0 || d.crater_depth > 3.0 ||
                !std::isfinite(d.radar_relief) || d.radar_relief < 0.0 || d.radar_relief > 4.0 ||
                !std::isfinite(d.belt_relief) || d.belt_relief < 0.0 || d.belt_relief > 3.0 ||
                !std::isfinite(d.storm_relief) || d.storm_relief < 0.0 || d.storm_relief > 3.0 ||
                !std::isfinite(d.color_shift) || d.color_shift < -1.0 || d.color_shift > 1.0 ||
                !std::isfinite(d.cloud_opacity) || d.cloud_opacity < 0.0 || d.cloud_opacity > 1.0 ||
                !std::isfinite(d.dust_opacity) || d.dust_opacity < 0.0 || d.dust_opacity > 1.0 ||
                !std::isfinite(d.ice_extent) || d.ice_extent < -1.0 || d.ice_extent > 1.0 ||
                !std::isfinite(d.band_contrast) || d.band_contrast < 0.0 || d.band_contrast > 3.0 ||
                !std::isfinite(d.storm_scale) || d.storm_scale < 0.0 || d.storm_scale > 3.0 ||
                !std::isfinite(d.ring_width) || d.ring_width < 0.0 || d.ring_width > 2.0 ||
                !std::isfinite(d.granulation) || d.granulation < 0.0 || d.granulation > 3.0 ||
                !std::isfinite(d.sunspot_strength) || d.sunspot_strength < 0.0 || d.sunspot_strength > 3.0 ||
                !std::isfinite(d.cassini_gap) || d.cassini_gap < 0.0 || d.cassini_gap > 3.0 ||
                !std::isfinite(d.axis_tilt_offset) || d.axis_tilt_offset < -30.0 ||
                d.axis_tilt_offset > 30.0 ||
                !std::isfinite(d.granule_scale) || d.granule_scale < 0.2 || d.granule_scale > 3.0 ||
                !std::isfinite(d.cloud_motion) || d.cloud_motion < 0.0 || d.cloud_motion > 3.0 ||
                !std::isfinite(d.ring_tilt_offset) || d.ring_tilt_offset < -30.0 ||
                d.ring_tilt_offset > 30.0 ||
                !std::isfinite(d.surface_detail) || d.surface_detail < 0.0 || d.surface_detail > 2.0 ||
                !std::isfinite(d.surface_roughness) || d.surface_roughness < 0.0 || d.surface_roughness > 1.0 ||
                !std::isfinite(d.atmosphere_density) || d.atmosphere_density < 0.0 || d.atmosphere_density > 2.0 ||
                !std::isfinite(d.cloud_altitude) || d.cloud_altitude < 0.005 || d.cloud_altitude > 0.06 ||
                !std::isfinite(d.cloud_shadow) || d.cloud_shadow < 0.0 || d.cloud_shadow > 1.0 ||
                !std::isfinite(d.band_warp) || d.band_warp < 0.0 || d.band_warp > 1.0 ||
                !std::isfinite(d.storm_longitude) || d.storm_longitude < 0.0 || d.storm_longitude > 1.0 ||
                !std::isfinite(d.storm_latitude) || d.storm_latitude < 0.08 || d.storm_latitude > 0.92 ||
                !std::isfinite(d.storm_aspect) || d.storm_aspect < 0.5 || d.storm_aspect > 2.0 ||
                !std::isfinite(d.storm_influence) || d.storm_influence < 0.0 || d.storm_influence > 0.25) {
                throw std::invalid_argument("Invalid body design override");
            }
        }
        const auto& a = body.appearance;
        if (!valid_color(a.primary) || !valid_color(a.secondary) ||
            !std::isfinite(a.bands) || a.bands < 0 || a.bands > 40 ||
            !std::isfinite(a.terrain) || a.terrain < 0 || a.terrain > 1 ||
            !std::isfinite(a.clouds) || a.clouds < 0 || a.clouds > 1 ||
            !std::isfinite(a.ring_width) || a.ring_width < 0 || a.ring_width > 2) {
            throw std::invalid_argument("Appearance values are outside supported ranges");
        }
    }
    if(std::none_of(project.bodies.begin(),project.bodies.end(),[](const auto& body){return body.mass>0;}))
        throw std::invalid_argument("At least one massive primary is required");
    for (const auto& body : project.bodies) {
        std::set<std::string> seen{body.id};
        std::string parent = body.parent_id;
        while (!parent.empty()) {
            if (!seen.insert(parent).second) throw std::invalid_argument("Body parent graph contains a cycle");
            const auto found = parents.find(parent);
            if (found == parents.end()) throw std::invalid_argument("Unknown body parent: " + parent);
            parent = found->second;
        }
    }
    validate_whfast_configuration(project);
}

} // namespace planet_sandbox
