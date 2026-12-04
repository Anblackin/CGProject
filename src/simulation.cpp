#include "planet_sandbox/simulation.h"
#include "planet_sandbox/celestial_dynamics.h"
#include "planet_sandbox/solar_system.h"

extern "C" {
#ifdef _MSC_VER
#define restrict __restrict
#else
#define restrict __restrict__
#endif
#include <rebound.h>
#include <binarydata.h>
#include <simulation.h>
#undef restrict
}

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace planet_sandbox {

struct Simulation::Impl {
    reb_simulation* simulation = nullptr;
    double time_limit = 100000.0;
    double trail_interval = 0.0;
    double last_record = -1.0;
    std::vector<CollisionEvent> events;
    std::vector<BodyTrail> trails;
    std::map<std::string, std::string> registered_bodies;
    bool legacy_orbit_primary = false;

    ~Impl() { reb_simulation_free(simulation); }

    static REB_COLLISION_RESOLVE_OUTCOME merge_collision(reb_simulation* simulation, reb_collision collision) {
        auto* self = static_cast<Impl*>(simulation->extras);
        const auto first = collision.p1 < collision.p2 ? collision.p1 : collision.p2;
        const auto second = collision.p1 < collision.p2 ? collision.p2 : collision.p1;
        const auto& a = simulation->particles[first];
        const auto& b = simulation->particles[second];
        const std::string a_id = a.name ? a.name : "";
        const std::string b_id = b.name ? b.name : "";
        const auto identity_a = self->registered_bodies.find(a_id);
        const auto identity_b = self->registered_bodies.find(b_id);
        if (identity_a == self->registered_bodies.end() || identity_b == self->registered_bodies.end() || a_id == b_id) {
            simulation->status = REB_STATUS_GENERIC_ERROR;
            return REB_COLLISION_RESOLVE_OUTCOME_REMOVE_NONE;
        }
        const auto catalog_rank = [](const std::string& id) {
            for (std::size_t i = 0; i < 9; ++i) {
                if (id == body_kind_id(solar_body_kind(i))) return static_cast<int>(i);
            }
            return 100;
        };
        const bool second_wins = b.m > a.m ||
            (b.m == a.m && (catalog_rank(b_id) < catalog_rank(a_id) ||
                            (catalog_rank(b_id) == catalog_rank(a_id) && b_id < a_id)));
        const std::string survivor = second_wins ? b_id : a_id;
        const std::string absorbed = second_wins ? a_id : b_id;
        const auto& target=second_wins?b:a;
        const auto& incoming=second_wins?a:b;
        const double dx=incoming.x-target.x, dy=incoming.y-target.y, dz=incoming.z-target.z;
        const double distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        const double vx=incoming.vx-target.vx, vy=incoming.vy-target.vy, vz=incoming.vz-target.vz;
        const double speed=std::sqrt(vx*vx+vy*vy+vz*vz);
        const WorldVector normal=distance>1e-12 ? WorldVector{dx/distance,dy/distance,dz/distance}
            : speed>1e-12 ? WorldVector{-vx/speed,-vy/speed,-vz/speed} : WorldVector{1,0,0};
        const double total_mass=a.m+b.m;
        CollisionContact contact;
        contact.normal=normal;
        contact.survivor_position={target.x,target.y,target.z};
        contact.position={target.x+normal.x*target.r,target.y+normal.y*target.r,target.z+normal.z*target.r};
        contact.velocity={(a.m*a.vx+b.m*b.vx)/total_mass,(a.m*a.vy+b.m*b.vy)/total_mass,(a.m*a.vz+b.m*b.vz)/total_mass};
        contact.relative_speed=speed;
        contact.survivor_radius=target.r; contact.absorbed_radius=incoming.r;
        self->events.push_back({simulation->t, survivor, absorbed, contact});
        const auto outcome = reb_collision_resolve_merge(simulation, collision);
        if (second_wins) reb_particle_set_name(&simulation->particles[first], identity_b->first.c_str());
        self->merge_parent_links(second_wins ? identity_b : identity_a, second_wins ? identity_a : identity_b);
        return outcome;
    }

    void merge_parent_links(std::map<std::string, std::string>::iterator survivor,
                            std::map<std::string, std::string>::iterator absorbed) {
        // A surviving descendant takes the absorbed ancestor's place before
        // its former ancestors can be reattached below it.
        for (auto ancestor = registered_bodies.find(survivor->second); ancestor != registered_bodies.end();
             ancestor = registered_bodies.find(ancestor->second)) {
            if (ancestor == absorbed) {
                survivor->second = absorbed->second;
                break;
            }
        }
        for (auto& body : registered_bodies) {
            if (body.second == absorbed->first) body.second = survivor->first;
        }
        registered_bodies.erase(absorbed);
    }

    const std::map<std::string, std::string>::value_type& identity(const reb_particle& particle) const {
        const auto found = particle.name ? registered_bodies.find(particle.name) : registered_bodies.end();
        if (found == registered_bodies.end()) throw std::runtime_error("REBOUND lost a registered body identity");
        return *found;
    }

    void record_positions() {
        if (last_record >= 0 && simulation->t - last_record < trail_interval - 1e-10) return;
        last_record = simulation->t;
        for (std::size_t i = 0; i < simulation->N; ++i) {
            const auto& particle = simulation->particles[i];
            const auto& id = identity(particle).first;
            auto found = std::find_if(trails.begin(), trails.end(), [&](const BodyTrail& trail) { return trail.id == id; });
            if (found == trails.end()) {
                trails.push_back({id, {}});
                found = trails.end() - 1;
            }
            found->points.push_back({particle.x, particle.y, particle.z});
            if (found->points.size() > 1024) found->points.erase(found->points.begin());
        }
    }
};

Simulation::Simulation(const Project& project) : impl_(new Impl) {
    validate_project(project);
    impl_->legacy_orbit_primary = project.units == SimulationUnits::Teaching && !project.flexible_catalog &&
        std::none_of(project.bodies.begin(), project.bodies.end(), [](const BodySpec& body) {
            return !body.parent_id.empty();
        });
    impl_->simulation = reb_simulation_create();
    if (!impl_->simulation) throw std::runtime_error("Could not initialize REBOUND");
    auto* simulation = impl_->simulation;
    simulation->extras = impl_.get();
    impl_->time_limit = simulation_time_limit(project);
    impl_->trail_interval = project.duration_days > 0 ? 0.5 : 0.0;
    simulation->G = planet_sandbox::gravitational_constant(project);
    simulation->dt = 0.001;
    simulation->rand_seed=0x504c414eU; // fixed collision-order stream; preserved by checkpoints
    reb_simulation_set_integrator(simulation, "ias15");
    simulation->collision = reb_simulation::REB_COLLISION_LINE;
    simulation->collision_resolve = &Impl::merge_collision;
    for (const auto& body : project.bodies) {
        impl_->registered_bodies.emplace(body.id, body.parent_id);
        reb_particle particle{};
        particle.x = body.position.x;
        particle.y = body.position.y;
        particle.z = body.position.z;
        particle.vx = body.velocity.x;
        particle.vy = body.velocity.y;
        particle.vz = body.velocity.z;
        particle.m = body.mass;
        particle.r = body.radius;
        reb_simulation_add(simulation, particle);
        reb_particle_set_name(&simulation->particles[simulation->N - 1], body.id.c_str());
    }
    bool merged = true;
    while (merged) {
        merged = false;
        for (std::size_t i = 0; i < simulation->N && !merged; ++i) {
            for (std::size_t j = i + 1; j < simulation->N; ++j) {
                const auto& a = simulation->particles[i];
                const auto& b = simulation->particles[j];
                const double dx = a.x - b.x;
                const double dy = a.y - b.y;
                const double dz = a.z - b.z;
                if (std::hypot(dx, dy, dz) <= a.r + b.r) {
                    reb_collision collision{};
                    collision.p1 = i;
                    collision.p2 = j;
                    const auto result = Impl::merge_collision(simulation, collision);
                    if (result != REB_COLLISION_RESOLVE_OUTCOME_REMOVE_P2 ||
                        reb_simulation_remove_particle(simulation, j) != 0) {
                        throw std::runtime_error("Could not remove merged particle");
                    }
                    merged = true;
                    break;
                }
            }
        }
    }
    impl_->record_positions();
}

Simulation::~Simulation() = default;
Simulation::Simulation(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

std::unique_ptr<Simulation> Simulation::clone() const {
    auto copy=std::make_unique<Impl>();
    copy->simulation=reb_simulation_create();
    if(!copy->simulation)throw std::runtime_error("Could not copy simulation checkpoint");
    REB_BINARYDATA_ERROR_CODE warnings=REB_BINARYDATA_WARNING_NONE;
    reb_simulation_copy_with_messages(copy->simulation,impl_->simulation,&warnings);
    // Callback pointers are intentionally rebound below. Every other warning
    // represents an incomplete checkpoint and must not be silently accepted.
    if((int(warnings)&~int(REB_BINARYDATA_WARNING_POINTERS))!=0)
        throw std::runtime_error("REBOUND could not copy a complete checkpoint");
    copy->events=impl_->events;copy->trails=impl_->trails;copy->registered_bodies=impl_->registered_bodies;
    copy->time_limit=impl_->time_limit;copy->trail_interval=impl_->trail_interval;copy->last_record=impl_->last_record;
    copy->legacy_orbit_primary = impl_->legacy_orbit_primary;
    if (copy->simulation->N != impl_->simulation->N) throw std::runtime_error("REBOUND checkpoint lost particles");
    for (std::size_t index = 0; index < copy->simulation->N; ++index) {
        if (copy->identity(copy->simulation->particles[index]).first !=
            impl_->identity(impl_->simulation->particles[index]).first) {
            throw std::runtime_error("REBOUND checkpoint changed a body identity");
        }
    }
    copy->simulation->extras=copy.get();
    copy->simulation->collision_resolve=&Impl::merge_collision;
    return std::unique_ptr<Simulation>(new Simulation(std::move(copy)));
}

double Simulation::gravitational_constant() const {
    return impl_->simulation->G;
}

double Simulation::time_limit() const {
    return impl_->time_limit;
}

bool Simulation::uses_legacy_orbit_primary() const {
    return impl_->legacy_orbit_primary;
}

void Simulation::apply_impulse(const std::string& body,WorldVec3 delta) {
    if(!std::isfinite(delta.x)||!std::isfinite(delta.y)||!std::isfinite(delta.z)||
       std::hypot(delta.x,delta.y,delta.z)>10000)
        throw std::invalid_argument("Velocity change must be finite and at most 10000 simulation units");
    auto* sim=impl_->simulation;
    for(std::size_t i=0;i<sim->N;++i) {
        auto& particle=sim->particles[i];
        if(particle.name && body==particle.name) {
            particle.vx+=delta.x;particle.vy+=delta.y;particle.vz+=delta.z;
            reb_simulation_set_integrator(sim,"ias15");
            sim->dt=.001;
            return;
        }
    }
    throw std::invalid_argument("Selected body is no longer active");
}

void Simulation::advance_to(double time) {
    if (!std::isfinite(time) || time < impl_->simulation->t || time > impl_->time_limit) {
        throw std::invalid_argument("Target time must be finite, nonnegative, and not earlier than current time");
    }
    if (time == impl_->simulation->t) return;
    if(impl_->simulation->N==1) {
        auto& b=impl_->simulation->particles[0];const double dt=time-impl_->simulation->t;
        b.x+=b.vx*dt;b.y+=b.vy*dt;b.z+=b.vz*dt;impl_->simulation->t=time;
        impl_->record_positions();return;
    }
    const double start = impl_->simulation->t;
    const int samples = std::clamp(static_cast<int>(std::ceil(std::min(time - start, 256.0) / 0.025)), 1, 256);
    for (int i = 1; i <= samples; ++i) {
        const auto status = reb_simulation_integrate(impl_->simulation,
                                                     start + (time - start) * i / samples);
        if (status != REB_STATUS_SUCCESS) throw std::runtime_error("REBOUND integration did not finish");
        impl_->record_positions();
    }
}

SceneSnapshot Simulation::snapshot() const {
    SceneSnapshot snapshot;
    snapshot.time = impl_->simulation->t;
    snapshot.events = impl_->events;
    snapshot.trails = impl_->trails;
    for (std::size_t i = 0; i < impl_->simulation->N; ++i) {
        const reb_particle& particle = impl_->simulation->particles[i];
        const auto& identity = impl_->identity(particle);
        snapshot.bodies.push_back({identity.first, {particle.x, particle.y, particle.z},
                                   {particle.vx, particle.vy, particle.vz}, particle.m, particle.r, identity.second});
    }
    return snapshot;
}

} // namespace planet_sandbox
