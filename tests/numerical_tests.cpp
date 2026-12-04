#include "planet_sandbox/session.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>
using namespace planet_sandbox;

static void explicit_massless_probe_is_accepted() {
    std::istringstream input(R"({"schema_version":2,"bodies":[
      {"id":"star","mass":1,"radius":0.001,"position":[0,0],"velocity":[0,0]},
      {"id":"probe","mass":0,"radius":0.001,"position":[1,0],"velocity":[0,1],"test_particle":true}]})");
    bool accepted=true;
    try { auto project=read_project(input); Simulation simulation(project); }
    catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; accepted=false; }
    assert(accepted && "Explicit zero-mass probes must be accepted");
}
static void near(double a,double b,double tolerance=1e-10) {assert(std::abs(a-b)<tolerance);}
static Project circular() {
    Project p;p.bodies={{"star","Star",1,.001,{0,0},{}},{"planet","Planet",.001,.001,{1,0},{0,std::sqrt(1.001)}}};
    return p;
}
static void invalid_massless_and_solver_settings_are_rejected() {
    auto p=circular();p.bodies[1].mass=0;
    bool rejected=false;try {validate_project(p);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    p.bodies[1].test_particle=true;validate_project(p);
    p.bodies[0].mass=0;p.bodies[0].test_particle=true;
    rejected=false;try {validate_project(p);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    p=circular();p.integrator.tolerance=0;
    rejected=false;try {validate_project(p);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    p=circular();p.integrator.kind=IntegratorKind::WHFast;p.integrator.timestep=.02;validate_project(p);
    p.integrator.timestep=1;
    rejected=false;try {validate_project(p);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    p.integrator.timestep=.02;p.bodies[1].velocity={0,2};
    rejected=false;try {validate_project(p);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    p.bodies[1].velocity={0,.7};
    rejected=false;try {validate_project(p);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    p=circular();p.integrator.kind=IntegratorKind::WHFast;p.integrator.timestep=.02;p.bodies[1].mass=.1;
    rejected=false;try {validate_project(p);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
}
static void solvers_follow_analytic_two_body_orbit() {
    const double period=2*3.14159265358979323846/std::sqrt(1.001);
    for(const auto solver:{IntegratorKind::IAS15,IntegratorKind::WHFast}) {
        auto p=circular();p.integrator.kind=solver;p.integrator.timestep=.02;
        Simulation sim(p);sim.advance_to(period*8);
        const auto s=sim.snapshot();
        near(s.bodies[1].position.x-s.bodies[0].position.x,1,1e-7);
        near(s.bodies[1].position.y-s.bodies[0].position.y,0,1e-7);
        assert(sim.active_integrator()==solver);
        const auto d=sim.diagnostics();assert(std::abs(d.relative_energy_drift)<1e-8);
        assert(d.angular_drift<1e-9 && d.com_drift<1e-9);
    }
}
static void eccentric_orbit_closes_and_fixed_step_converges() {
    auto p=circular();p.bodies[1].position={.8,0};p.bodies[1].velocity={0,std::sqrt(1.001*1.2/.8)};
    const double period=2*3.14159265358979323846/std::sqrt(1.001);
    Simulation adaptive(p);adaptive.advance_to(period);
    const auto exact=adaptive.snapshot();near(exact.bodies[1].position.x-exact.bodies[0].position.x,.8,1e-9);
    near(exact.bodies[1].position.y-exact.bodies[0].position.y,0,1e-9);
    p.bodies.push_back({"outer","Outer",.001,.001,{3,0},{0,std::sqrt(1.001/3)}});
    p.integrator.kind=IntegratorKind::WHFast;p.integrator.timestep=.04;
    Simulation coarse(p);coarse.advance_to(period*3/7);
    p.integrator.timestep=.01;Simulation fine(p);fine.advance_to(period*3/7);
    auto adaptive_project=p;adaptive_project.integrator.kind=IntegratorKind::IAS15;
    Simulation reference_eccentric(adaptive_project);reference_eccentric.advance_to(period*3/7);
    const auto error=[&](const Simulation& sim) {
        const auto s=sim.snapshot(),r=reference_eccentric.snapshot();
        return std::hypot(s.bodies[1].position.x-r.bodies[1].position.x,s.bodies[1].position.y-r.bodies[1].position.y);
    };
    assert(error(fine)<error(coarse));assert(error(fine)<1e-5);
    auto checkpoint=fine.clone();fine.advance_to(period);checkpoint->advance_to(period);
    near(fine.snapshot().bodies[1].position.y,checkpoint->snapshot().bodies[1].position.y);
}
static void impulses_are_physical_changes_and_clone_preserves_accounting() {
    Project p;p.bodies={{"body","Body",2,.01,{1,2,3},{1,0,0}}};
    Simulation sim(p);sim.advance_to(2);sim.apply_impulse("body",{0,3,0});sim.advance_to(4);
    const auto d=sim.diagnostics();near(d.energy,10);near(d.impulse_energy,9);
    near(d.energy_drift,0);near(d.com_drift,0);near(d.angular_drift,0);assert(d.impulses==1);
    auto copy=sim.clone();copy->advance_to(8);const auto c=copy->diagnostics();
    near(c.impulse_energy,9);near(c.com_drift,0);near(c.angular_drift,0);assert(c.impulses==1);
    near(sim.snapshot().diagnostics.impulse_energy,9);
}
static void collisions_are_accounted_separately() {
    Project p;p.bodies={{"a","A",1,.1,{0,0},{}},{"b","B",2,.1,{.3,0},{-1,.1}}};
    Simulation sim(p);const auto initial=sim.diagnostics();sim.advance_to(.2);
    const auto d=sim.diagnostics();assert(d.collisions==1 && sim.snapshot().bodies.size()==1);
    near(d.energy-initial.energy,d.collision_energy,1e-7);assert(std::abs(d.relative_energy_drift)<1e-7);
    assert(d.angular_drift<1e-8 && d.com_drift<1e-8);
    auto copy=sim.clone();copy->advance_to(.5);near(copy->diagnostics().collision_energy,d.collision_energy);
    assert(copy->diagnostics().collisions==1);
}
static void near_zero_energy_remains_normalized() {
    auto p=circular();p.bodies[1].velocity={0,std::sqrt(2.0)};
    Simulation sim(p);sim.advance_to(.5);const auto d=sim.diagnostics();
    assert(std::isfinite(d.relative_energy_drift) && d.energy_scale>.001);
    assert(std::abs(d.relative_energy_drift)<1e-10);
}
static void probes_have_no_backreaction_or_identity_changes() {
    auto p=circular();Simulation control(p);
    BodySpec probe{"probe","Probe",0,.00001,{1.2,0},{0,.8}};probe.test_particle=true;
    p.bodies.insert(p.bodies.begin(),probe);Simulation sim(p);
    sim.apply_impulse("probe",{.01,.02});sim.advance_to(3);control.advance_to(3);
    for(const auto& expected:control.snapshot().bodies) {
        bool found=false;for(const auto& actual:sim.snapshot().bodies)if(actual.id==expected.id) {
            near(actual.position.x,expected.position.x,1e-11);near(actual.position.y,expected.position.y,1e-11);found=true;
        }assert(found);
    }
    near(sim.diagnostics().impulse_energy,0);assert(sim.diagnostics().impulses==1);
    p.bodies[0].position=p.bodies[1].position;Simulation collision(p);
    assert(collision.snapshot().bodies.size()==2);near(collision.snapshot().bodies[0].radius,.001);
    assert(std::isfinite(collision.diagnostics().energy));
}
static void mission_and_solver_json_and_replay() {
    auto p=circular();p.mission_id="orbit-change";p.bodies[1].test_particle=true;p.bodies[1].mass=0;
    p.integrator.timestep=.025;p.integrator.tolerance=1e-12;
    SandboxSession s(p);assert(s.mode()==SessionMode::Simulate && !s.playing());
    s.step(.2);assert(!s.project().experiment);near(s.project().mission_playhead,.2);
    std::stringstream before;write_project(before,s.project_for_save());SandboxSession before_restore(read_project(before));
    near(before_restore.snapshot().time,.2);assert(!before_restore.project().experiment);
    bool rejected=false;try{s.apply_impulse("star",{.01,0});}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    s.apply_impulse("planet",{0,.1});s.seek(1);
    std::stringstream file;write_project(file,s.project_for_save());auto saved=read_project(file);
    near(saved.integrator.timestep,.025);near(saved.integrator.tolerance,1e-12);assert(saved.bodies[1].test_particle);
    SandboxSession restored(saved);near(restored.snapshot().time,1);
    near(restored.diagnostics().impulse_energy,s.diagnostics().impulse_energy);assert(restored.diagnostics().impulses==1);
    restored.seek(.1);assert(restored.diagnostics().impulses==0);restored.seek(1);
    near(restored.snapshot().bodies[1].position.y,s.snapshot().bodies[1].position.y);
    restored.return_to_design();assert(restored.project().mission_id=="orbit-change");
    near(restored.project().mission_playhead,0);
    p.mission_id="unknown";rejected=false;try{validate_project(p);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    auto wh=circular();wh.integrator.kind=IntegratorKind::WHFast;wh.integrator.timestep=.02;
    std::stringstream config;write_project(config,wh);assert(read_project(config).integrator.kind==IntegratorKind::WHFast);
}
static void whfast_unsafe_impulse_is_atomic() {
    auto p=circular();p.integrator.kind=IntegratorKind::WHFast;p.integrator.timestep=.02;Simulation sim(p);
    const auto before=sim.snapshot();bool rejected=false;
    try{sim.apply_impulse("planet",{0,2});}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected);near(sim.snapshot().bodies[1].velocity.y,before.bodies[1].velocity.y);
    assert(sim.diagnostics().impulses==0);sim.advance_to(.5);
}
int main() {
    explicit_massless_probe_is_accepted();invalid_massless_and_solver_settings_are_rejected();
    solvers_follow_analytic_two_body_orbit();eccentric_orbit_closes_and_fixed_step_converges();
    impulses_are_physical_changes_and_clone_preserves_accounting();
    collisions_are_accounted_separately();near_zero_energy_remains_normalized();
    probes_have_no_backreaction_or_identity_changes();mission_and_solver_json_and_replay();whfast_unsafe_impulse_is_atomic();
    std::cout<<"Numerical credibility tests passed\n";
}
