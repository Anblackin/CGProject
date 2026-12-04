#include "planet_sandbox/celestial_optics.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace planet_sandbox;
int main() {
    OpticalBody sun{"sun",{0,0,100},1};
    assert(solar_visibility({0,0,0},sun,{},"earth").fraction==1);
    OpticalBody blocker{"moon",{0,0,10},.2};
    assert(solar_visibility({0,0,0},sun,{blocker},"earth").fraction==0);
    assert(solar_visibility({0,0,0},sun,{blocker},"moon").fraction==1);
    blocker.center.x=.15;
    const auto partial=solar_visibility({0,0,0},sun,{blocker},"earth");
    assert(partial.fraction>0 && partial.fraction<1 && partial.occluders.size()==1);
    auto duplicate=blocker;duplicate.id="another";
    const auto both=solar_visibility({0,0,0},sun,{blocker,duplicate},"earth");
    assert(std::abs(both.fraction-partial.fraction)<.002); // union, not product
    blocker.center.z=200;
    assert(solar_visibility({0,0,0},sun,{blocker},"earth").fraction==1);
    const auto bright=display_transform({8,2,1},0,true);
    assert(bright[0]>bright[1] && bright[1]>bright[2] && bright[0]<1);
    assert(display_transform({.1,.2,.3},1,false)[0]==.2);
    const auto sky=directional_sky({1,0,0},.001);
    assert(sky==directional_sky({1,0,0},.001));
    assert(sky!=directional_sky({0,1,0},.001));
    std::cout<<"Finite-source shadow union, exposure and sky passed\n";
}
