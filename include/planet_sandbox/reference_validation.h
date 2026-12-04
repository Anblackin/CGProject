#pragma once
#include "planet_sandbox/simulation.h"
#include <string>
#include <vector>
namespace planet_sandbox {
struct ReferenceResidual {std::string body;double day=0,position_error_km=0,numerical_difference_km=0;};
struct ReferenceValidation {
    bool applicable=false;
    std::string explanation;
    std::vector<ReferenceResidual> residuals;
    double maximum_position_error_km=0,maximum_numerical_difference_km=0;
};
bool matches_observed_initial_conditions(const Project& project);
ReferenceValidation validate_observed_trajectory(const Project& project);
} // namespace planet_sandbox
