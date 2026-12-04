#include "planet_sandbox/session.h"
#include "planet_sandbox/celestial_dynamics.h"
#include "planet_sandbox/solar_system.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace planet_sandbox {

SandboxSession::SandboxSession(Project project) : project_(std::move(project)) {
    validate_project(project_);
    simulation_.reset(new Simulation(project_));
    if(project_.experiment || !project_.mission_id.empty()) {
        const double time=project_.experiment?project_.experiment->playhead:project_.mission_playhead;
        mode_=SessionMode::Simulate;initialize_run();
        // Reject impossible future interventions before replacing a live document.
        advance_to(project_.experiment && !project_.experiment->impulses.empty()?
            std::max(time,project_.experiment->impulses.back().time):time);
        observed_events_.clear();seek(time);
    }
}

std::optional<SceneSnapshot> SandboxSession::reference_snapshot() const {
    if (!reference_simulation_) return std::nullopt;
    return reference_simulation_->snapshot();
}

void SandboxSession::record_events() {
    for (const CollisionEvent& event : simulation_->snapshot().events) {
        const auto found = std::find_if(observed_events_.begin(), observed_events_.end(),
            [&](const CollisionEvent& seen) {
                return seen.survivor == event.survivor && seen.absorbed == event.absorbed;
            });
        if (found == observed_events_.end()) observed_events_.push_back(event);
    }
}

void SandboxSession::replace_project(Project project) {
    if (mode_ != SessionMode::Design) throw std::logic_error("Return to Design before editing");
    validate_project(project);
    if(project.experiment || !project.mission_id.empty()) {
        const auto revision=project_revision_;
        SandboxSession candidate(std::move(project));
        *this=std::move(candidate);project_revision_=revision+1;return;
    }
    auto next = std::make_unique<Simulation>(project);
    project_ = std::move(project);
    simulation_ = std::move(next);
    checkpoints_.clear();next_impulse_=0;pending_time_=0;last_seek_origin_=0;
    ++project_revision_;
}

void SandboxSession::add_planet() {
    if (mode_ != SessionMode::Design) throw std::logic_error("Return to Design before editing");
    if (project_.solar_system && !project_.flexible_catalog) throw std::logic_error("The solar-system catalog is fixed");
    if (project_.bodies.size() >= (project_.flexible_catalog ? 64u : 32u)) throw std::invalid_argument("Project is full");

    Project next = project_;
    int number = 1;
    std::string id;
    do {
        id = "planet-" + std::to_string(number++);
    } while (std::any_of(next.bodies.begin(), next.bodies.end(),
                         [&](const BodySpec& existing) { return existing.id == id; }));

    BodySpec body;
    body.id = id;
    body.name = "Planet " + std::to_string(number - 1);
    body.appearance.seed = static_cast<std::uint32_t>(number * 41);
    const BodySpec& anchor = next.bodies.front();
    const bool physical = next.units == SimulationUnits::Astronomical;
    if (physical) {
        body.mass = 3.0e-6;
        body.radius = 6371.0 / astronomical_unit_km;
        body.physical_radius = body.radius;
        body.display_radius = .31;
    }
    if (next.flexible_catalog) body.parent_id = anchor.id;
    const double base_radius = std::max({next.view_extent * 0.5,
                                         anchor.radius + body.radius + 0.4, 0.6});
    constexpr double golden_angle = 2.399963229728653;
    bool placed = false;
    for (int attempt = 0; attempt < 256; ++attempt) {
        const double radius = base_radius + (attempt / 32) * std::max(0.4, base_radius * 0.35);
        const double angle = attempt * golden_angle;
        const WorldVec3 candidate{anchor.position.x + radius * std::cos(angle),
                                  anchor.position.y + radius * std::sin(angle), anchor.position.z};
        const bool overlaps = std::any_of(next.bodies.begin(), next.bodies.end(),
                                          [&](const BodySpec& existing) {
            const double dx = candidate.x - existing.position.x;
            const double dy = candidate.y - existing.position.y;
            const double dz = candidate.z - existing.position.z;
            const double clearance = body.radius + existing.radius + (physical ? 0.0 : 0.05);
            return std::hypot(dx, dy, dz) <= clearance;
        });
        if (overlaps) continue;
        body.position = candidate;
        const double central_mass = physical ? anchor.mass + body.mass : anchor.mass;
        const double speed = std::sqrt(gravitational_constant(next) * central_mass / radius);
        body.velocity = {anchor.velocity.x - speed * std::sin(angle),
                         anchor.velocity.y + speed * std::cos(angle), anchor.velocity.z};
        next.view_extent = std::max(next.view_extent,
                                    std::max(std::abs(candidate.x), std::abs(candidate.y)) +
                                        body.radius * next.display_scale + 0.3);
        placed = true;
        break;
    }
    if (!placed) throw std::runtime_error("Could not place a new planet");
    next.bodies.push_back(std::move(body));
    replace_project(std::move(next));
}

void SandboxSession::reset_body_design(BodyKind kind) {
    if (mode_ != SessionMode::Design) throw std::logic_error("Return to Design before editing");
    if ((!project_.solar_system && !project_.flexible_catalog) || kind == BodyKind::Custom) {
        throw std::invalid_argument("Reset requires a solar-system body");
    }
    const auto matches = [kind](const BodySpec& body) { return body.kind == kind; };
    const auto found = std::find_if(project_.bodies.begin(), project_.bodies.end(), matches);
    if (found == project_.bodies.end()) throw std::invalid_argument("Body is not in the project");
    if (std::any_of(found + 1, project_.bodies.end(), matches)) {
        throw std::invalid_argument("Reset requires a body ID when multiple bodies have the same kind");
    }
    reset_body_design(found->id);
}

void SandboxSession::reset_body_design(const std::string& id) {
    if (mode_ != SessionMode::Design) throw std::logic_error("Return to Design before editing");
    Project next = project_;
    const auto found = std::find_if(next.bodies.begin(), next.bodies.end(),
                                    [&](const BodySpec& body) { return body.id == id; });
    if (found == next.bodies.end()) throw std::invalid_argument("Body is not in the project");
    if ((!next.solar_system && !next.flexible_catalog) || found->kind == BodyKind::Custom) {
        throw std::invalid_argument("Reset requires a solar-system body");
    }
    found->design = baseline_design(found->kind);
    replace_project(std::move(next));
}

void SandboxSession::begin_simulation() {
    pending_time_=0;
    initialize_run();advance_to(0);
    mode_ = SessionMode::Simulate;
    playing_ = true;
    last_seek_origin_=0;
}

void SandboxSession::return_to_design() {
    pending_time_=0;
    if(project_.experiment){project_.experiment.reset();++project_revision_;}
    if(project_.mission_playhead!=0){project_.mission_playhead=0;++project_revision_;}
    checkpoints_.clear();next_impulse_=0;
    simulation_ = std::make_unique<Simulation>(project_);
    reference_simulation_.reset();
    observed_events_.clear();
    mode_ = SessionMode::Design;
    playing_ = false;
    checkpoints_.clear();last_seek_origin_=0;
}

void SandboxSession::reset_simulation() {
    pending_time_=0;
    initialize_run();advance_to(0);checkpoint_experiment();
    playing_ = false;
    last_seek_origin_=0;
}

void SandboxSession::set_playing(bool playing) {
    if (mode_ != SessionMode::Simulate && playing) {
        throw std::logic_error("Start simulation before playing");
    }
    playing_ = playing;
    if(!playing)pending_time_=0;
    if(!playing)checkpoint_experiment();
}

void SandboxSession::set_speed(double speed) {
    if (!std::isfinite(speed) || speed < 0.1 || speed > 20.0) {
        throw std::invalid_argument("Speed must be between 0.1 and 20");
    }
    speed_ = speed;
}

void SandboxSession::advance(double real_seconds) {
    if (!std::isfinite(real_seconds) || real_seconds < 0.0) {
        throw std::invalid_argument("Elapsed time must be nonnegative and finite");
    }
    if (!playing_) return;
    const double now=simulation_->snapshot().time;
    const double limit=simulation_time_limit(project_);
    pending_time_=std::min(limit-now,pending_time_+std::min(real_seconds,100000.0)*speed_);
    const double increment=std::min(pending_time_,std::max(.25,.1*speed_));
    const double time=now+increment;
    advance_to(time);
    pending_time_=std::max(0.0,pending_time_-increment);
    if(time>=limit){playing_=false;pending_time_=0;}
}

void SandboxSession::step(double simulated_seconds) {
    if (mode_ != SessionMode::Simulate) throw std::logic_error("Start simulation before stepping");
    if (!std::isfinite(simulated_seconds) || simulated_seconds <= 0.0) {
        throw std::invalid_argument("Step must be positive and finite");
    }
    pending_time_=0;
    const double time = std::min(simulation_time_limit(project_),simulation_->snapshot().time + simulated_seconds);
    advance_to(time);checkpoint_experiment();
}

void SandboxSession::seek(double simulated_time) {
    if (mode_ != SessionMode::Simulate) throw std::logic_error("Start simulation before seeking");
    if (!std::isfinite(simulated_time) || simulated_time < 0.0 || simulated_time > simulation_time_limit(project_)) {
        throw std::invalid_argument("Seek time must be finite and between 0 and 100000");
    }
    playing_ = false;
    pending_time_=0;
    {
        auto found=checkpoints_.end();
        for(auto it=checkpoints_.begin();it!=checkpoints_.end();++it)
            if(it->time<=simulated_time && (found==checkpoints_.end()||it->time>=found->time))found=it;
        const double current=simulation_->snapshot().time;
        if(found!=checkpoints_.end() && (simulated_time<current || found->time>current)) {
            simulation_=found->simulation->clone();
            reference_simulation_=found->reference?found->reference->clone():nullptr;
            next_impulse_=found->next;
            if(project_.experiment && next_impulse_==0)reference_simulation_=simulation_->clone();
        }else if(simulated_time<current) {
            initialize_run();
        }
    }
    last_seek_origin_=simulation_->snapshot().time;
    advance_to(simulated_time);checkpoint_experiment();
}

void SandboxSession::initialize_run() {
    simulation_=std::make_unique<Simulation>(project_);
    if (project_.experiment) reference_simulation_=std::make_unique<Simulation>(project_);
    else if (project_.solar_system && project_.duration_days > 0)
        reference_simulation_=std::make_unique<Simulation>(make_observed_year_project());
    else if (project_.solar_system && !project_.flexible_catalog && project_.units == SimulationUnits::Teaching)
        reference_simulation_=std::make_unique<Simulation>(make_solar_system_project());
    else reference_simulation_.reset();
    next_impulse_=0;checkpoints_.clear();observed_events_.clear();
    store_checkpoint();record_events();
}

void SandboxSession::store_checkpoint() {
    checkpoints_.push_back({simulation_->snapshot().time,next_impulse_,simulation_->clone(),
                            reference_simulation_?reference_simulation_->clone():nullptr});
    if(checkpoints_.size()>16)checkpoints_.erase(checkpoints_.begin()+1); // retain initial state
}

void SandboxSession::advance_to(double time) {
    if(project_.experiment) {
        const auto& events=project_.experiment->impulses;
        while(next_impulse_<events.size() && events[next_impulse_].time<=time) {
            const auto& event=events[next_impulse_];
            simulation_->advance_to(event.time);
            if(next_impulse_==0)reference_simulation_=simulation_->clone();
            else if(reference_simulation_)reference_simulation_->advance_to(event.time);
            simulation_->apply_impulse(event.body,event.delta);++next_impulse_;
            store_checkpoint();
        }
    }
    simulation_->advance_to(time);
    if(reference_simulation_)reference_simulation_->advance_to(time);
    const bool cached=std::any_of(checkpoints_.begin(),checkpoints_.end(),[&](const Checkpoint& checkpoint) {
        return std::abs(checkpoint.time-time)<.5;
    });
    if(!cached)store_checkpoint();
    record_events();
    checkpoint_experiment();
}

void SandboxSession::apply_impulse(const std::string& body,WorldVec3 delta) {
    if(mode_!=SessionMode::Simulate||playing_)throw std::logic_error("Pause simulation before changing velocity");
    if(!project_.mission_id.empty() && std::none_of(project_.bodies.begin(),project_.bodies.end(),[&](const auto& b){
        return b.id==body&&b.test_particle;
    }))throw std::invalid_argument("Mission velocity changes must target a probe");
    if(delta.x==0 && delta.y==0 && delta.z==0)return;
    auto next=simulation_->clone();next->apply_impulse(body,delta); // validate before modifying branch
    const double time=simulation_->snapshot().time;
    auto run=project_.experiment.value_or(ExperimentRun{});
    run.impulses.resize(next_impulse_);
    if(run.impulses.size()>=1024)throw std::invalid_argument("Experiment is full (1024 interventions)");
    run.impulses.push_back({time,body,delta});run.playhead=time;
    if(next_impulse_==0)reference_simulation_=simulation_->clone();
    simulation_=std::move(next);project_.experiment=std::move(run);++next_impulse_;++project_revision_;
    pending_time_=0;
    checkpoints_.erase(std::remove_if(checkpoints_.begin(),checkpoints_.end(),[&](const auto& c){return c.time>=time;}),checkpoints_.end());
    observed_events_.clear();record_events();store_checkpoint();
}

OrbitPrediction SandboxSession::predict(double duration,int samples,std::optional<VelocityImpulse> pending) const {
    auto input=prediction_input(pending);
    return predict_orbit(*input.simulation,duration,samples,input.future);
}

OrbitPredictionInput SandboxSession::prediction_input(std::optional<VelocityImpulse> pending) const {
    if(mode_!=SessionMode::Simulate)throw std::logic_error("Start simulation before predicting");
    auto copy=simulation_->clone();std::vector<VelocityImpulse> future;
    if(pending)copy->apply_impulse(pending->body,pending->delta);
    else if(project_.experiment)future.assign(project_.experiment->impulses.begin()+next_impulse_,project_.experiment->impulses.end());
    return {std::move(copy),std::move(future)};
}

bool SandboxSession::undo_impulse() {
    if(mode_!=SessionMode::Simulate||playing_||!project_.experiment||project_.experiment->impulses.empty())return false;
    const double time=simulation_->snapshot().time;
    project_.experiment->impulses.pop_back();
    if(project_.experiment->impulses.empty())project_.experiment.reset();
    initialize_run();advance_to(time);checkpoint_experiment();++project_revision_;
    return true;
}

Project SandboxSession::project_for_save() const {
    auto result=project_;
    if(result.experiment)result.experiment->playhead=simulation_->snapshot().time;
    if(!result.mission_id.empty())result.mission_playhead=simulation_->snapshot().time;
    return result;
}

void SandboxSession::checkpoint_experiment() {
    if(!project_.mission_id.empty() && project_.mission_playhead!=simulation_->snapshot().time) {
        project_.mission_playhead=simulation_->snapshot().time;++project_revision_;
    }
    if(project_.experiment && project_.experiment->playhead!=simulation_->snapshot().time) {
        project_.experiment->playhead=simulation_->snapshot().time;++project_revision_;
    }
}

} // namespace planet_sandbox
