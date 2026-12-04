#include "planet_sandbox/session.h"
#include "planet_sandbox/orbit_prediction.h"
#include <cassert>
#include <cmath>
#include <sstream>
#include <iostream>
using namespace planet_sandbox;
static Project ballistic() {
    Project p;p.bodies={{"probe","Probe",1,.01,{0,0},{1,0}}};return p;
}
static void near(double a,double b){assert(std::abs(a-b)<1e-9);}
static void replay_and_prediction() {
    SandboxSession s(ballistic());s.begin_simulation();s.seek(1);
    s.apply_impulse("probe",{0,1});
    auto forecast=s.predict(2,16);
    near(forecast.snapshot.bodies[0].position.x,3);near(forecast.snapshot.bodies[0].position.y,2);
    near(s.snapshot().time,1);near(s.snapshot().bodies[0].position.y,0);
    s.seek(3);near(s.snapshot().bodies[0].position.y,2);
    assert(s.reference_snapshot());near(s.reference_snapshot()->bodies[0].position.y,0);
    s.seek(.5);near(s.snapshot().bodies[0].velocity.y,0);
    assert(s.reference_snapshot());near(s.reference_snapshot()->bodies[0].position.x,.5);
    s.seek(1);near(s.snapshot().bodies[0].velocity.y,1);
    s.seek(3);near(s.snapshot().bodies[0].position.y,2);
    s.seek(.5);s.apply_impulse("probe",{0,-1}); // future edit replaced, not applied twice
    s.seek(3);near(s.snapshot().bodies[0].position.y,-2.5);
    assert(s.project().experiment->impulses.size()==1);
    std::ostringstream out;write_project(out,s.project_for_save());
    std::istringstream input(out.str());SandboxSession restored(read_project(input));
    assert(restored.mode()==SessionMode::Simulate && !restored.playing());
    near(restored.snapshot().time,3);near(restored.snapshot().bodies[0].position.y,-2.5);
    restored.seek(.25);near(restored.snapshot().bodies[0].velocity.y,0);
    restored.seek(3);near(restored.snapshot().bodies[0].position.y,-2.5);
}
static void invalid_operations_are_atomic() {
    SandboxSession s(ballistic());s.begin_simulation();
    bool rejected=false;try{s.apply_impulse("probe",{1,0});}catch(const std::logic_error&){rejected=true;}
    assert(rejected);s.set_playing(false);
    rejected=false;try{s.apply_impulse("absent",{1,0});}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected && !s.project().experiment);
    s.apply_impulse("probe",{0,1});s.seek(0);near(s.snapshot().bodies[0].velocity.y,1);
    rejected=false;try{s.predict(100001,16);}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected);
    auto p=s.project_for_save();p.experiment->impulses[0].time=-1;
    rejected=false;try{validate_project(p);}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected);
    assert(s.undo_impulse());
    assert(!s.project().experiment);near(s.snapshot().bodies[0].velocity.y,0);
}
static void gravitational_checkpoint_and_collision_identity() {
    Project p;p.bodies={{"sun","Sun",1,.01,{0,0},{}},{"planet","Planet",.001,.01,{1,0},{0,1}}};
    SandboxSession s(p);s.begin_simulation();s.seek(.7);s.apply_impulse("planet",{.02,.05});
    const auto prediction=s.predict(1.3,64);
    s.seek(2);const auto final=s.snapshot();
    for(std::size_t i=0;i<final.bodies.size();++i) {
        near(final.bodies[i].position.x,prediction.snapshot.bodies[i].position.x);
        near(final.bodies[i].position.y,prediction.snapshot.bodies[i].position.y);
    }
    std::ostringstream saved;write_project(saved,s.project_for_save());std::istringstream stream(saved.str());
    SandboxSession restored(read_project(stream));
    for(std::size_t i=0;i<final.bodies.size();++i)near(restored.snapshot().bodies[i].position.x,final.bodies[i].position.x);
    restored.seek(.2);restored.seek(2);
    for(std::size_t i=0;i<final.bodies.size();++i)near(restored.snapshot().bodies[i].position.y,final.bodies[i].position.y);
    Project collision;collision.bodies={{"a","A",1,.1,{0,0},{}},{"b","B",2,.1,{.3,0},{-1,0}}};
    Simulation sim(collision);auto clone=sim.clone();sim.advance_to(.1);clone->advance_to(.1);
    assert(sim.snapshot().events.size()==1 && clone->snapshot().events.size()==1);
    assert(sim.snapshot().bodies[0].id=="b" && clone->snapshot().bodies[0].id=="b");
    auto merged=clone->clone();merged->apply_impulse("b",{.01,0});
}
static void simultaneous_collision_reloads_keep_the_target_identity() {
    Project p;p.bodies={{"a","A",.001,.1,{-.3,0},{1,0}},{"b","B",.001,.1,{0,0},{0,0}},{"c","C",.001,.1,{.3,0},{-1,0}}};
    SandboxSession s(p);s.begin_simulation();s.set_playing(false);
    for(const auto& id:{"a","b","c"})s.apply_impulse(id,{0,.01});
    s.seek(.2);assert(s.snapshot().bodies.size()==1);
    const auto winner=s.snapshot().bodies.front().id;s.apply_impulse(winner,{.01,0});
    std::ostringstream document;write_project(document,s.project_for_save());
    for(int i=0;i<40;++i) {
        std::istringstream input(document.str());SandboxSession loaded(read_project(input));
        assert(loaded.snapshot().bodies.size()==1 && loaded.snapshot().bodies.front().id==winner);
        near(loaded.snapshot().bodies.front().velocity.x,s.snapshot().bodies.front().velocity.x);
    }
}
int main(int argc,char**){
    if(argc>1) {simultaneous_collision_reloads_keep_the_target_identity();return 0;}
    replay_and_prediction();invalid_operations_are_atomic();gravitational_checkpoint_and_collision_identity();
    simultaneous_collision_reloads_keep_the_target_identity();std::cout<<"Experiment replay and prediction passed\n";
}
