#include "planet_sandbox/orbit_prediction.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
namespace planet_sandbox {
OrbitPrediction predict_orbit(Simulation& simulation,double duration,int samples,
                               const std::vector<VelocityImpulse>& future) {
    const auto start=simulation.snapshot();
    if(!std::isfinite(duration)||duration<=0||duration>100||samples<2||samples>256)
        throw std::invalid_argument("Prediction duration must be (0,100], with 2..256 samples");
    duration=std::min(duration,std::max(0.0,simulation.time_limit()-start.time));
    OrbitPrediction result;
    const double gravity=simulation.gravitational_constant();
    const bool legacy_primary=simulation.uses_legacy_orbit_primary();
    for(const auto& b:start.bodies)result.trails.push_back({b.id,{b.position}});
    if(duration==0) {
        result.snapshot=start;
        return result;
    }
    struct PairState {double closest=1e300,time=0,radial=0;std::string orbiter;bool escaped=false;};
    std::map<std::pair<std::string,std::string>,PairState> pairs;
    std::size_t next=0;
    for(int i=0;i<=samples;++i) {
        const double target=std::min(simulation.time_limit(),start.time+duration*i/samples);
        while(next<future.size() && future[next].time<=target) {
            simulation.advance_to(future[next].time);
            simulation.apply_impulse(future[next].body,future[next].delta);++next;
        }
        simulation.advance_to(target);const auto frame=simulation.snapshot();
        if(i>0)for(const auto& b:frame.bodies) {
            const auto trail=std::find_if(result.trails.begin(),result.trails.end(),[&](const auto& t){return t.id==b.id;});
            if(trail!=result.trails.end())trail->points.push_back(b.position);
        }
        const auto primary=legacy_primary ? std::max_element(frame.bodies.begin(),frame.bodies.end(),
            [](const auto& a,const auto& b){return a.mass<b.mass;}) : frame.bodies.end();
        for(std::size_t a=0;a<frame.bodies.size();++a)for(std::size_t b=a+1;b<frame.bodies.size();++b) {
            const auto& x=frame.bodies[a];const auto& y=frame.bodies[b];
            const double dx=y.position.x-x.position.x,dy=y.position.y-x.position.y,dz=y.position.z-x.position.z;
            const double vx=y.velocity.x-x.velocity.x,vy=y.velocity.y-x.velocity.y,vz=y.velocity.z-x.velocity.z;
            const double radius=std::hypot(dx,dy,dz),radial=dx*vx+dy*vy+dz*vz;
            auto& state=pairs[{x.id,y.id}];
            if(radius<state.closest){state.closest=radius;state.time=target;}
            const bool x_orbits_y=x.parent_id==y.id || (primary!=frame.bodies.end() && y.id==primary->id);
            const bool y_orbits_x=y.parent_id==x.id || (primary!=frame.bodies.end() && x.id==primary->id);
            if(x_orbits_y || y_orbits_x) {
                const auto& orbit=x_orbits_y?x:y;
                const auto& parent=x_orbits_y?y:x;
                const bool same_orbit=state.orbiter==orbit.id;
                if(!same_orbit)state.escaped=false;
                state.orbiter=orbit.id;
                if(same_orbit && state.radial<0 && radial>=0)
                    result.events.push_back({OrbitEventKind::Periapsis,target,radius,orbit.id,parent.id});
                if(same_orbit && state.radial>0 && radial<=0)
                    result.events.push_back({OrbitEventKind::Apoapsis,target,radius,orbit.id,parent.id});
                const double energy=.5*(vx*vx+vy*vy+vz*vz)-gravity*(x.mass+y.mass)/std::max(radius,1e-15);
                if(!state.escaped && energy>0 && radial>0) {
                    result.events.push_back({OrbitEventKind::Escape,target,radius,orbit.id,parent.id});state.escaped=true;
                }
            } else state.orbiter.clear();
            state.radial=radial;
        }
    }
    for(const auto& pair:pairs)result.events.push_back({OrbitEventKind::ClosestApproach,pair.second.time,pair.second.closest,pair.first.first,pair.first.second});
    result.snapshot=simulation.snapshot();
    for(const auto& event:result.snapshot.events)if(event.time>=start.time)
        result.events.push_back({OrbitEventKind::Collision,event.time,0,event.survivor,event.absorbed});
    std::stable_sort(result.events.begin(),result.events.end(),[](const auto& a,const auto& b){return a.time<b.time;});
    return result;
}
}
