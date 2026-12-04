#pragma once
#include "planet_sandbox/project.h"
#include <string>
#include <vector>

namespace planet_sandbox {
struct MissionDefinition {
    std::string id, title, objective, allowed_actions;
    double window_start=0, window_end=0;
};
enum class MissionOutcome { InProgress, Succeeded, Failed };
struct MissionAssessment {
    MissionOutcome outcome=MissionOutcome::InProgress;
    double assessed_time=0, closest_distance=0, closest_time=0;
    double periapsis=0, apoapsis=0, turn_degrees=0, energy_gain=0;
    bool probe_alive=true, controls_valid=true;
    std::string explanation;
};
const std::vector<MissionDefinition>& experiment_missions();
const MissionDefinition& mission_definition(const std::string& id);
Project make_experiment_mission(const std::string& id);
std::vector<VelocityImpulse> mission_example_solution(const std::string& id);
// Replays the saved initial state and interventions; never advances a live session.
MissionAssessment assess_experiment_mission(const Project& saved_project);
} // namespace planet_sandbox
