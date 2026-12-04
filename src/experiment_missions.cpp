#include "planet_sandbox/experiment_missions.h"
#include "planet_sandbox/celestial_dynamics.h"
#include "planet_sandbox/solar_system.h"
#include "planet_sandbox/simulation.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace planet_sandbox {
namespace {
constexpr double pi=3.14159265358979323846;
WorldVec3 sub(WorldVec3 a,WorldVec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
double dot(WorldVec3 a,WorldVec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
double norm(WorldVec3 a){return std::sqrt(dot(a,a));}
WorldVec3 cross(WorldVec3 a,WorldVec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
const BodyState* body(const SceneSnapshot& s,const char* id) {
    const auto it=std::find_if(s.bodies.begin(),s.bodies.end(),[&](const auto& b){return b.id==id;});
    return it==s.bodies.end()?nullptr:&*it;
}
bool same(WorldVec3 a,WorldVec3 b){return norm(sub(a,b))<1e-13;}
bool matches_initial(const Project& p,const Project& expected) {
    if(p.units!=expected.units||p.bodies.size()!=expected.bodies.size()||
       std::abs(gravitational_constant(p)-gravitational_constant(expected))>1e-16)return false;
    for(const auto& a:expected.bodies) {
        const auto it=std::find_if(p.bodies.begin(),p.bodies.end(),[&](const auto& b){return b.id==a.id;});
        if(it==p.bodies.end()||it->mass!=a.mass||it->radius!=a.radius||
           it->test_particle!=a.test_particle||!same(it->position,a.position)||!same(it->velocity,a.velocity))return false;
    }
    return true;
}
}
const std::vector<MissionDefinition>& experiment_missions() {
    static const std::vector<MissionDefinition> definitions={
        {"orbit-change","Raise the orbit","From a circular 1 AU orbit, reach periapsis 0.98-1.02 AU and apoapsis 1.49-1.55 AU during days 20-60.",
         "Pause and burn the massless probe once during days 0-5. Delta-v <= 0.004 AU/day. Initial states stay fixed.",20,60},
        {"mars-approach","Rendezvous with Mars","Bring the probe within 0.01 AU of Mars during days 240-280. This is a flyby, not a landing or capture.",
         "One impulsive probe burn during days 0-5, delta-v <= 0.004 AU/day; coast under gravity afterwards.",240,280},
        {"jupiter-flyby","Turn at Jupiter","Pass 0.001-0.02 AU from Jupiter during days 10-50, turn at least 15 degrees in its moving frame and gain heliocentric specific energy. Evaluate after day 50.",
         "One targeting burn on the massless probe during days 0-5, delta-v <= 0.004 AU/day. No powered burn at closest approach.",10,60}};
    return definitions;
}
const MissionDefinition& mission_definition(const std::string& id) {
    const auto& defs=experiment_missions();
    const auto found=std::find_if(defs.begin(),defs.end(),[&](const auto& d){return d.id==id;});
    if(found==defs.end())throw std::invalid_argument("Unknown experiment mission: "+id);
    return *found;
}
Project make_experiment_mission(const std::string& id) {
    mission_definition(id);
    auto p=make_physical_solar_system_project(false);
    const std::string target=id=="mars-approach"?"mars":id=="jupiter-flyby"?"jupiter":"sun";
    p.bodies.erase(std::remove_if(p.bodies.begin(),p.bodies.end(),[&](const auto& b){return b.id!="sun"&&b.id!=target;}),p.bodies.end());
    p.experiment.reset();p.mission_id=id;p.mission_playhead=0;p.duration_days=0;
    auto& sun=p.bodies.front();sun.position={};sun.velocity={};
    const double mu=gravitational_constant(p);
    BodySpec probe;probe.id="probe";probe.name="Probe";probe.mass=0;probe.test_particle=true;
    probe.radius=1e-9;probe.physical_radius=1e-9;probe.display_radius=.035;probe.parent_id="sun";
    probe.appearance.primary="#f4d27a";probe.appearance.secondary="#c87f29";probe.appearance.clouds=0;
    probe.position={1,0,0};probe.velocity={0,std::sqrt(mu),0};
    if(id=="mars-approach") {
        const double r=1.524,a=(1+r)*.5,T=pi*std::sqrt(a*a*a/mu);
        const double phase=pi-std::sqrt(mu/(r*r*r))*T;
        auto& mars=p.bodies[1];mars.position={r*std::cos(phase),r*std::sin(phase),0};
        mars.velocity={-std::sqrt(mu/r)*std::sin(phase),std::sqrt(mu/r)*std::cos(phase),0};
    } else if(id=="jupiter-flyby") {
        auto& j=p.bodies[1];j.position={5.2,0,0};j.velocity={0,std::sqrt(mu/5.2),0};
        probe.position={5.08,-.045,0};probe.velocity={.004,j.velocity.y,0};probe.parent_id="jupiter";
    }
    p.bodies.push_back(probe);p.view_extent=id=="jupiter-flyby"?6:2;p.display_scale=1;
    validate_project(p);return p;
}
std::vector<VelocityImpulse> mission_example_solution(const std::string& id) {
    const auto p=make_experiment_mission(id);const double mu=gravitational_constant(p);
    if(id=="jupiter-flyby")return {{0,"probe",{0,.0013,0}}};
    const double a=1.26;
    return {{0,"probe",{0,std::sqrt(mu*(2-1/a))-std::sqrt(mu),0}}};
}
MissionAssessment assess_experiment_mission(const Project& p) {
    const auto& def=mission_definition(p.mission_id);MissionAssessment result;
    result.assessed_time=p.mission_playhead;result.closest_distance=1e100;
    result.controls_valid=matches_initial(p,make_experiment_mission(p.mission_id));
    const auto burns=p.experiment?p.experiment->impulses:std::vector<VelocityImpulse>{};
    if(burns.size()>1)result.controls_valid=false;
    for(const auto& burn:burns)
        if(burn.body!="probe"||burn.time<0||burn.time>5||norm(burn.delta)>.004)result.controls_valid=false;
    if(!result.controls_valid) {
        result.outcome=MissionOutcome::Failed;result.explanation="Initial physics or allowed controls changed; start the task again.";return result;
    }
    const double end=std::min(p.mission_playhead,def.window_end);
    auto initial=p;initial.experiment.reset();initial.mission_id.clear();initial.mission_playhead=0;
    Simulation sim(initial);std::size_t next=0;
    WorldVec3 incoming{};double initial_energy=0;bool entered=false,condition=false;
    for(double target=0;;target=std::min(end,target+.25)) {
        while(next<burns.size()&&burns[next].time<=target) {
            sim.advance_to(burns[next].time);sim.apply_impulse("probe",burns[next].delta);++next;
        }
        sim.advance_to(target);const auto snap=sim.snapshot();
        const auto* probe=body(snap,"probe");const auto* sun=body(snap,"sun");
        if(!probe||!sun){result.probe_alive=false;break;}
        const auto r=sub(probe->position,sun->position),v=sub(probe->velocity,sun->velocity);
        const double mu=gravitational_constant(p)*sun->mass;
        const double E=.5*dot(v,v)-mu/norm(r),h2=dot(cross(r,v),cross(r,v));
        if(p.mission_id=="orbit-change") {
            if(E<0) {
                const double a=-mu/(2*E),e=std::sqrt(std::max(0.0,1+2*E*h2/(mu*mu)));
                result.periapsis=a*(1-e);result.apoapsis=a*(1+e);
                condition=target>=def.window_start&&result.periapsis>=.98&&result.periapsis<=1.02&&result.apoapsis>=1.49&&result.apoapsis<=1.55;
            }
        } else {
            const auto* host=body(snap,p.mission_id=="mars-approach"?"mars":"jupiter");
            if(!host){result.probe_alive=false;break;}
            const double distance=norm(sub(probe->position,host->position));
            if(target>=def.window_start&&target<=(p.mission_id=="jupiter-flyby"?50:def.window_end)&&distance<result.closest_distance) {
                result.closest_distance=distance;result.closest_time=target;
            }
            if(p.mission_id=="mars-approach")condition=result.closest_distance<=.01;
            else {
                const auto relative_v=sub(probe->velocity,host->velocity);
                if(!entered){incoming=relative_v;initial_energy=E;entered=true;}
                const double cosine=dot(incoming,relative_v)/(norm(incoming)*norm(relative_v));
                result.turn_degrees=std::acos(std::clamp(cosine,-1.0,1.0))*180/pi;
                result.energy_gain=E-initial_energy;
                condition=target>=50&&result.closest_distance>=.001&&result.closest_distance<=.02&&result.turn_degrees>=15&&result.energy_gain>0;
            }
        }
        if(target>=end)break;
    }
    if(condition&&result.probe_alive&&next>0) {
        result.outcome=MissionOutcome::Succeeded;result.explanation="Integrated trajectory meets the task thresholds.";
    } else if(!result.probe_alive||p.mission_playhead>=def.window_end) {
        result.outcome=MissionOutcome::Failed;result.explanation=result.probe_alive?"The trajectory did not meet the target within the observation window.":"The probe collided before completing the task.";
    } else result.explanation="Task in progress. Pause, adjust the probe velocity, then coast and evaluate.";
    return result;
}
} // namespace planet_sandbox
