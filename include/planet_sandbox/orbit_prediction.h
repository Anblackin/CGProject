#pragma once
#include "planet_sandbox/simulation.h"
namespace planet_sandbox {
enum class OrbitEventKind { ClosestApproach, Periapsis, Apoapsis, Escape, Collision };
struct OrbitEvent {
    OrbitEventKind kind=OrbitEventKind::ClosestApproach;
    double time=0,distance=0;
    std::string body,other;
};
struct OrbitPrediction {
    SceneSnapshot snapshot;
    std::vector<BodyTrail> trails;
    std::vector<OrbitEvent> events;
};
struct OrbitPredictionInput {
    std::unique_ptr<Simulation> simulation;
    std::vector<VelocityImpulse> future;
};
// Operates on a private simulation copy. Event times are sampled estimates.
OrbitPrediction predict_orbit(Simulation& simulation,double duration,int samples,
                               const std::vector<VelocityImpulse>& future={});
}
