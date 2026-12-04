#pragma once
#include "planet_sandbox/planet_visual.h"
#include <array>
#include <string>
#include <vector>
namespace planet_sandbox {
struct OpticalBody {std::string id;VisualVector center;double radius=0;};
struct SolarVisibility {double fraction=1;std::vector<std::string> occluders;};
SolarVisibility solar_visibility(VisualVector point,const OpticalBody& sun,
                                 const std::vector<OpticalBody>& bodies,const std::string& receiver);
std::array<double,3> display_transform(std::array<double,3> linear,double exposure_ev,bool tone_mapping);
std::array<double,3> directional_sky(VisualVector direction,double pixel_angle);
}
