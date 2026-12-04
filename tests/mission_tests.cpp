#include "planet_sandbox/experiment_missions.h"
#include "planet_sandbox/session.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>
using namespace planet_sandbox;
int main() {
    for(const auto& def:experiment_missions()) {
        auto project=make_experiment_mission(def.id);
        assert(project.bodies.back().test_particle && project.bodies.back().mass==0);
        SandboxSession session(project);
        assert(session.mode()==SessionMode::Simulate && !session.playing());
        for(const auto& burn:mission_example_solution(def.id)) {
            session.seek(burn.time);session.apply_impulse(burn.body,burn.delta);
        }
        session.seek(def.window_end);
        auto saved=session.project_for_save();
        const auto result=assess_experiment_mission(saved);
        std::cout<<def.id<<" closest="<<result.closest_distance<<" turn="<<result.turn_degrees
                 <<" peri="<<result.periapsis<<" apo="<<result.apoapsis<<" "<<result.explanation<<std::endl;
        assert(result.outcome==MissionOutcome::Succeeded);
        std::stringstream file;write_project(file,saved);
        SandboxSession restored(read_project(file));
        assert(restored.mode()==SessionMode::Simulate && !restored.playing());
        assert(restored.snapshot().time==session.snapshot().time);
        const auto replay=assess_experiment_mission(restored.project_for_save());
        assert(replay.outcome==result.outcome && std::abs(replay.closest_distance-result.closest_distance)<1e-12);
        auto miss=make_experiment_mission(def.id);miss.mission_playhead=def.window_end;
        assert(assess_experiment_mission(miss).outcome==MissionOutcome::Failed);
        miss.mission_playhead=0;assert(assess_experiment_mission(miss).outcome==MissionOutcome::InProgress);
    }
    auto modified=make_experiment_mission("orbit-change");modified.bodies.front().mass=2;
    modified.mission_playhead=60;
    assert(!assess_experiment_mission(modified).controls_valid);
    std::cout<<"Mission solutions, failures and replay passed\n";
}
