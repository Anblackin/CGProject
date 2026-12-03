#include "planet_sandbox/session.h"
#include "planet_sandbox/solar_system.h"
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
    std::cout << "Runtime clock tests passed\n";
}
