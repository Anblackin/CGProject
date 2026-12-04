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
#include <limits>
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
    IntegratorSettings settings;
    NumericalDiagnostics initial;
    double total_mass=0, impulse_energy=0, collision_energy=0, expected_epoch=0;
    WorldVec3 expected_com, expected_velocity, expected_angular;
    std::size_t impulse_count=0,collision_count=0;
    bool collision_needs_reset=false;

    NumericalDiagnostics measure(std::size_t skip=std::numeric_limits<std::size_t>::max()) const {
        std::vector<NumericalBody> bodies;
        for(std::size_t i=0;i<simulation->N;++i)if(i!=skip) {
            const auto& p=simulation->particles[i];bodies.push_back({{p.x,p.y,p.z},{p.vx,p.vy,p.vz},p.m});
        }
        return measure_numerical_state(bodies,simulation->G);
    }
    void account_change(const NumericalDiagnostics& before,const NumericalDiagnostics& after,bool collision) {
        if(collision){collision_energy+=after.energy-before.energy;++collision_count;}
        else {impulse_energy+=after.energy-before.energy;++impulse_count;}
        const double dt=simulation->t-expected_epoch;
        expected_com.x+=expected_velocity.x*dt+after.center_of_mass.x-before.center_of_mass.x;
        expected_com.y+=expected_velocity.y*dt+after.center_of_mass.y-before.center_of_mass.y;
        expected_com.z+=expected_velocity.z*dt+after.center_of_mass.z-before.center_of_mass.z;
        expected_epoch=simulation->t;
        expected_velocity.x+=(after.linear_momentum.x-before.linear_momentum.x)/total_mass;
        expected_velocity.y+=(after.linear_momentum.y-before.linear_momentum.y)/total_mass;
        expected_velocity.z+=(after.linear_momentum.z-before.linear_momentum.z)/total_mass;
        expected_angular.x+=after.angular_momentum.x-before.angular_momentum.x;
        expected_angular.y+=after.angular_momentum.y-before.angular_momentum.y;
        expected_angular.z+=after.angular_momentum.z-before.angular_momentum.z;
    }
    NumericalDiagnostics diagnostics() const {
        auto d=measure();d.impulse_energy=impulse_energy;d.collision_energy=collision_energy;
        d.impulses=impulse_count;d.collisions=collision_count;
        d.energy_drift=d.energy-initial.energy-impulse_energy-collision_energy;
        d.relative_energy_drift=d.energy_drift/std::max({initial.energy_scale,d.energy_scale,1e-300});
        d.angular_drift=std::hypot(d.angular_momentum.x-expected_angular.x,d.angular_momentum.y-expected_angular.y,d.angular_momentum.z-expected_angular.z);
        const double dt=simulation->t-expected_epoch;
        d.com_drift=std::hypot(d.center_of_mass.x-expected_com.x-expected_velocity.x*dt,
                             d.center_of_mass.y-expected_com.y-expected_velocity.y*dt,
                             d.center_of_mass.z-expected_com.z-expected_velocity.z*dt);
        return d;
    }
    void configure_integrator() {
        if(settings.kind==IntegratorKind::IAS15) {
            auto* state=static_cast<reb_integrator_ias15_state*>(reb_simulation_set_integrator(simulation,"ias15"));
            if(!state)throw std::runtime_error("Could not configure IAS15");
            state->epsilon=settings.tolerance;
        }else {
            auto* state=static_cast<reb_integrator_whfast_state*>(reb_simulation_set_integrator(simulation,"whfast"));
            if(!state)throw std::runtime_error("Could not configure WHFast");
            state->safe_mode=1;
        }
        // IAS15 adapts its step; begin conservatively after discontinuities.
        simulation->dt=settings.kind==IntegratorKind::IAS15?std::min(.001,settings.timestep):settings.timestep;
        simulation->did_modify_particles=1;
    }
    void guard_whfast(double horizon=0) const {
        Project current;current.integrator=settings;current.gravitational_constant=simulation->G;
        double primary_mass=0;
        for(std::size_t i=0;i<simulation->N;++i) {
            const auto& p=simulation->particles[i];BodySpec b;
            b.id=identity(p).first;b.mass=p.m;b.radius=p.r;b.position={p.x,p.y,p.z};b.velocity={p.vx,p.vy,p.vz};
            b.parent_id=identity(p).second;b.test_particle=p.m==0;current.bodies.push_back(b);
            primary_mass=std::max(primary_mass,p.m);
        }
        validate_whfast_configuration(current);
        const auto primary=std::max_element(current.bodies.begin(),current.bodies.end(),[](const auto& a,const auto& b){return a.mass<b.mass;});
        for(std::size_t i=0;i<current.bodies.size();++i)for(std::size_t j=0;j<i;++j) {
            const auto& a=current.bodies[i];const auto& b=current.bodies[j];
            WorldVec3 r{a.position.x-b.position.x,a.position.y-b.position.y,a.position.z-b.position.z};
            WorldVec3 v{a.velocity.x-b.velocity.x,a.velocity.y-b.velocity.y,a.velocity.z-b.velocity.z};
            const double vv=v.x*v.x+v.y*v.y+v.z*v.z;
            const double closest=vv>0?std::clamp(-(r.x*v.x+r.y*v.y+r.z*v.z)/vv,0.0,horizon):0;
            const auto radius=[&](const BodySpec& body){return std::hypot(body.position.x-primary->position.x,body.position.y-primary->position.y,body.position.z-primary->position.z);};
            const double hill=(&a==&*primary||&b==&*primary)?0:1.5*(radius(a)+radius(b))*std::cbrt((a.mass+b.mass)/(3*primary_mass));
            if(std::hypot(r.x+v.x*closest,r.y+v.y*closest,r.z+v.z*closest)<=std::max(5*(a.radius+b.radius),hill))
                throw std::invalid_argument("WHFast close-encounter safeguard: use IAS15 in Design");
        }
    }

    ~Impl() { reb_simulation_free(simulation); }

    static void after_step(reb_simulation* simulation) {
        auto* self=static_cast<Impl*>(simulation->extras);
        if(self->collision_needs_reset) {
            // A merger changes the force field discontinuously. Discard the old
            // predictor after the integrator step has returned to REBOUND.
            self->collision_needs_reset=false;self->configure_integrator();
        }
    }

    static REB_COLLISION_RESOLVE_OUTCOME merge_collision(reb_simulation* simulation, reb_collision collision) {
        auto* self = static_cast<Impl*>(simulation->extras);
        const auto before=self->measure();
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
        contact.velocity=total_mass>0?WorldVec3{(a.m*a.vx+b.m*b.vx)/total_mass,(a.m*a.vy+b.m*b.vy)/total_mass,(a.m*a.vz+b.m*b.vz)/total_mass}:
            WorldVec3{target.vx,target.vy,target.vz};
        contact.relative_speed=speed;
        contact.survivor_radius=target.r; contact.absorbed_radius=incoming.r;
        self->events.push_back({simulation->t, survivor, absorbed, contact});
        REB_COLLISION_RESOLVE_OUTCOME outcome;
        if(a.m==0||b.m==0) {
            // Absorbing a probe cannot alter the massive body's orbit or radius.
            const auto saved=target;
            simulation->particles[first].x=saved.x;simulation->particles[first].y=saved.y;simulation->particles[first].z=saved.z;
            simulation->particles[first].vx=saved.vx;simulation->particles[first].vy=saved.vy;simulation->particles[first].vz=saved.vz;
            simulation->particles[first].m=saved.m;simulation->particles[first].r=saved.r;
            outcome=collision.p1<collision.p2?REB_COLLISION_RESOLVE_OUTCOME_REMOVE_P2:REB_COLLISION_RESOLVE_OUTCOME_REMOVE_P1;
        }else outcome=reb_collision_resolve_merge(simulation, collision);
        if (second_wins) reb_particle_set_name(&simulation->particles[first], identity_b->first.c_str());
        self->merge_parent_links(second_wins ? identity_b : identity_a, second_wins ? identity_a : identity_b);
        self->account_change(before,self->measure(second),true);
        self->collision_needs_reset=true;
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
    impl_->settings=project.integrator;
    simulation->rand_seed=0x504c414eU; // fixed collision-order stream; preserved by checkpoints
    impl_->configure_integrator();
    simulation->collision = reb_simulation::REB_COLLISION_LINE;
    simulation->collision_resolve = &Impl::merge_collision;
    simulation->heartbeat = &Impl::after_step;
    std::vector<const BodySpec*> ordered;
    for(const auto& body:project.bodies)if(!body.test_particle)ordered.push_back(&body);
    // Jacobi coordinates need the dominant primary first. Preserve all other IDs.
    if(project.integrator.kind==IntegratorKind::WHFast) {
        const auto primary=*std::max_element(ordered.begin(),ordered.end(),[](const auto* a,const auto* b){return a->mass<b->mass;});
        std::stable_sort(ordered.begin(),ordered.end(),[primary](const auto* a,const auto* b){
            if(a==primary)return b!=primary;if(b==primary)return false;
            const auto distance=[primary](const auto* body){return std::hypot(body->position.x-primary->position.x,
                body->position.y-primary->position.y,body->position.z-primary->position.z);};
            return distance(a)<distance(b);
        });
    }
    const auto massive_count=ordered.size();
    for(const auto& body:project.bodies)if(body.test_particle)ordered.push_back(&body);
    for (const auto* spec : ordered) {
        const auto& body=*spec;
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
    simulation->N_active=massive_count;simulation->testparticle_type=0;
    impl_->initial=impl_->measure();impl_->expected_com=impl_->initial.center_of_mass;impl_->expected_angular=impl_->initial.angular_momentum;
    for(const auto& body:project.bodies)impl_->total_mass+=body.mass;
    impl_->expected_velocity={impl_->initial.linear_momentum.x/impl_->total_mass,
                              impl_->initial.linear_momentum.y/impl_->total_mass,
                              impl_->initial.linear_momentum.z/impl_->total_mass};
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
    if(impl_->collision_needs_reset)Impl::after_step(simulation);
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
    copy->settings=impl_->settings;copy->initial=impl_->initial;copy->total_mass=impl_->total_mass;
    copy->impulse_energy=impl_->impulse_energy;copy->collision_energy=impl_->collision_energy;
    copy->expected_epoch=impl_->expected_epoch;copy->expected_com=impl_->expected_com;
    copy->expected_velocity=impl_->expected_velocity;copy->expected_angular=impl_->expected_angular;
    copy->impulse_count=impl_->impulse_count;copy->collision_count=impl_->collision_count;
    copy->collision_needs_reset=impl_->collision_needs_reset;
    if (copy->simulation->N != impl_->simulation->N) throw std::runtime_error("REBOUND checkpoint lost particles");
    for (std::size_t index = 0; index < copy->simulation->N; ++index) {
        if (copy->identity(copy->simulation->particles[index]).first !=
            impl_->identity(impl_->simulation->particles[index]).first) {
            throw std::runtime_error("REBOUND checkpoint changed a body identity");
        }
    }
    copy->simulation->extras=copy.get();
    copy->simulation->collision_resolve=&Impl::merge_collision;
    copy->simulation->heartbeat=&Impl::after_step;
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

NumericalDiagnostics Simulation::diagnostics() const {return impl_->diagnostics();}
IntegratorKind Simulation::active_integrator() const {return impl_->settings.kind;}

void Simulation::apply_impulse(const std::string& body,WorldVec3 delta) {
    if(!std::isfinite(delta.x)||!std::isfinite(delta.y)||!std::isfinite(delta.z)||
       std::hypot(delta.x,delta.y,delta.z)>10000)
        throw std::invalid_argument("Velocity change must be finite and at most 10000 simulation units");
    auto* sim=impl_->simulation;
    for(std::size_t i=0;i<sim->N;++i) {
        auto& particle=sim->particles[i];
        if(particle.name && body==particle.name) {
            const auto before=impl_->measure();
            const auto old=WorldVec3{particle.vx,particle.vy,particle.vz};
            particle.vx+=delta.x;particle.vy+=delta.y;particle.vz+=delta.z;
            try {if(impl_->settings.kind==IntegratorKind::WHFast)impl_->guard_whfast();}
            catch(...) {particle.vx=old.x;particle.vy=old.y;particle.vz=old.z;throw;}
            impl_->account_change(before,impl_->measure(),false);
            impl_->configure_integrator();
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
    if(impl_->settings.kind==IntegratorKind::WHFast) {
        auto original=clone();
        try {
            while(impl_->simulation->t<time) {
                const double step=std::min(impl_->settings.timestep,time-impl_->simulation->t);
                impl_->guard_whfast(step);
                impl_->simulation->dt=impl_->settings.timestep;
                const auto status=reb_simulation_integrate(impl_->simulation,impl_->simulation->t+step);
                if(status!=REB_STATUS_SUCCESS)throw std::runtime_error("WHFast integration did not finish");
                impl_->guard_whfast();impl_->record_positions();
            }
        }catch(...) {impl_=std::move(original->impl_);throw;}
        return;
    }
    if(impl_->simulation->N==1) {
        auto& b=impl_->simulation->particles[0];const double dt=time-impl_->simulation->t;
        b.x+=b.vx*dt;b.y+=b.vy*dt;b.z+=b.vz*dt;impl_->simulation->t=time;
        impl_->record_positions();return;
    }
    const double start = impl_->simulation->t;
    const int samples = std::clamp(static_cast<int>(std::ceil(std::min(time - start, 256.0) / 0.025)), 1, 256);
    for (int i = 1; i <= samples; ++i) {
        if(impl_->simulation->N==1) {
            auto& b=impl_->simulation->particles[0];const double dt=time-impl_->simulation->t;
            b.x+=b.vx*dt;b.y+=b.vy*dt;b.z+=b.vz*dt;impl_->simulation->t=time;
            impl_->record_positions();return;
        }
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
    snapshot.diagnostics=diagnostics();
    for (std::size_t i = 0; i < impl_->simulation->N; ++i) {
        const reb_particle& particle = impl_->simulation->particles[i];
        const auto& identity = impl_->identity(particle);
        snapshot.bodies.push_back({identity.first, {particle.x, particle.y, particle.z},
                                   {particle.vx, particle.vy, particle.vz}, particle.m, particle.r, identity.second});
    }
    return snapshot;
}

} // namespace planet_sandbox
