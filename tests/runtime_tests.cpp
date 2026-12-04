#include "planet_sandbox/session.h"
#include "planet_sandbox/solar_system.h"
#include "planet_sandbox/demo_presets.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace planet_sandbox;
int main() {
    SandboxSession s(make_solar_system_project());
    s.begin_simulation();
    s.advance(1.0);
    for (int i=0;i<20;++i) s.advance(0.0);
    assert(std::abs(s.snapshot().time-1.0)<1e-10); // slow frames must not lose time
    s.set_playing(false);
    s.advance(5);
    assert(std::abs(s.snapshot().time-1.0)<1e-10);
    auto p=make_solar_system_project();p.bodies[3].position={4,0};p.bodies[3].velocity={0,0};
    DemoPresets demo;demo.activate(DemoPreset::Collision,p);demo.advance(.5,1);
    for(int i=0;i<20;++i)demo.advance(0,1);
    assert(std::abs(demo.snapshot({}).time-.5)<1e-10);
    std::cout << "Runtime clock tests passed\n";
}
