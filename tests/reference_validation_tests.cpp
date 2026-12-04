#include "planet_sandbox/reference_validation.h"
#include "planet_sandbox/solar_system.h"
#include <cassert>
#include <iostream>
using namespace planet_sandbox;
int main() {
    auto p=make_observed_year_project();
    const auto result=validate_observed_trajectory(p);
    assert(result.applicable && result.residuals.size()==45);
    assert(result.maximum_position_error_km<1000);
    assert(result.maximum_numerical_difference_km<.1);
    assert(result.residuals.front().position_error_km==0);
    auto collisions=p;collisions.bodies.front().radius=100;
    assert(!matches_observed_initial_conditions(collisions));
    assert(!validate_observed_trajectory(collisions).applicable);
    p.bodies[3].position.z+=.001;
    assert(!matches_observed_initial_conditions(p));
    assert(!validate_observed_trajectory(p).applicable);
    assert(!validate_observed_trajectory(make_physical_solar_system_project()).applicable);
    std::cout<<"Independent Horizons positions: max residual "<<result.maximum_position_error_km
             <<" km; tighter-tolerance separation "<<result.maximum_numerical_difference_km<<" km\n";
}
