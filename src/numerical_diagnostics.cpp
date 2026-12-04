#include "planet_sandbox/numerical_diagnostics.h"
#include "planet_sandbox/celestial_dynamics.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace planet_sandbox {
NumericalDiagnostics measure_numerical_state(const std::vector<NumericalBody>& bodies, double gravity) {
    NumericalDiagnostics result;
    double mass=0, kinetic=0, potential=0;
    for(std::size_t i=0;i<bodies.size();++i) {
        const auto& b=bodies[i];
        if(b.mass==0)continue;
        const auto r=b.position,v=b.velocity;
        mass+=b.mass;
        kinetic+=.5*b.mass*(v.x*v.x+v.y*v.y+v.z*v.z);
        result.linear_momentum.x+=b.mass*v.x;result.linear_momentum.y+=b.mass*v.y;result.linear_momentum.z+=b.mass*v.z;
        result.center_of_mass.x+=b.mass*r.x;result.center_of_mass.y+=b.mass*r.y;result.center_of_mass.z+=b.mass*r.z;
        result.angular_momentum.x+=b.mass*(r.y*v.z-r.z*v.y);
        result.angular_momentum.y+=b.mass*(r.z*v.x-r.x*v.z);
        result.angular_momentum.z+=b.mass*(r.x*v.y-r.y*v.x);
        for(std::size_t j=0;j<i;++j) {
            const auto& a=bodies[j];if(a.mass==0)continue;
            const double distance=std::hypot(r.x-a.position.x,r.y-a.position.y,r.z-a.position.z);
            // Coincident finite-size bodies merge immediately; avoid an undefined baseline.
            if(distance>0)potential-=gravity*b.mass*a.mass/distance;
        }
    }
    if(mass>0) {result.center_of_mass.x/=mass;result.center_of_mass.y/=mass;result.center_of_mass.z/=mass;}
    result.energy=kinetic+potential;result.energy_scale=kinetic+std::abs(potential);
    return result;
}

void validate_whfast_configuration(const Project& project) {
    if(project.integrator.kind!=IntegratorKind::WHFast)return;
    if(project.bodies.size()<2)throw std::invalid_argument("WHFast requires a bound orbital system");
    const auto primary=std::max_element(project.bodies.begin(),project.bodies.end(),[](const auto& a,const auto& b){return a.mass<b.mass;});
    double other_mass=0;
    for(const auto& b:project.bodies)if(&b!=&*primary)other_mass+=b.mass;
    if(primary->mass<=0 || other_mass>.01*primary->mass)
        throw std::invalid_argument("WHFast requires a primary containing at least 99% of system mass");
    struct Orbit {const BodySpec* body;double peri,apo,axis;};std::vector<Orbit> orbits;
    for(const auto& b:project.bodies) {
        if(&b==&*primary)continue;
        if(!b.parent_id.empty()&&b.parent_id!=primary->id)
            throw std::invalid_argument("WHFast requires all orbits around the dominant primary");
        const WorldVec3 r{b.position.x-primary->position.x,b.position.y-primary->position.y,b.position.z-primary->position.z};
        const WorldVec3 v{b.velocity.x-primary->velocity.x,b.velocity.y-primary->velocity.y,b.velocity.z-primary->velocity.z};
        const double distance=std::hypot(r.x,r.y,r.z),mu=gravitational_constant(project)*(primary->mass+b.mass);
        const double vv=v.x*v.x+v.y*v.y+v.z*v.z,rv=r.x*v.x+r.y*v.y+r.z*v.z;
        const double ex=((vv-mu/distance)*r.x-rv*v.x)/mu;
        const double ey=((vv-mu/distance)*r.y-rv*v.y)/mu;
        const double ez=((vv-mu/distance)*r.z-rv*v.z)/mu;
        const double eccentricity=std::hypot(ex,ey,ez),axis=1/(2/distance-vv/mu);
        if(!std::isfinite(axis)||axis<=0||!std::isfinite(eccentricity)||eccentricity>.3)
            throw std::invalid_argument("WHFast requires bound orbits with eccentricity at most 0.3");
        const double period=2*3.14159265358979323846*std::sqrt(axis*axis*axis/mu);
        if(project.integrator.timestep>period/40)
            throw std::invalid_argument("WHFast timestep must be at most one fortieth of the shortest orbital period");
        if(axis*(1-eccentricity)<=5*(primary->radius+b.radius))
            throw std::invalid_argument("WHFast orbit approaches the primary too closely");
        orbits.push_back({&b,axis*(1-eccentricity),axis*(1+eccentricity),axis});
    }
    std::sort(orbits.begin(),orbits.end(),[](const auto& a,const auto& b){return a.axis<b.axis;});
    for(std::size_t i=1;i<orbits.size();++i) {
        const auto& a=orbits[i-1];const auto& b=orbits[i];
        const double hill=3*.5*(a.axis+b.axis)*std::cbrt((a.body->mass+b.body->mass)/(3*primary->mass));
        if(b.peri-a.apo<=std::max(hill,5*(a.body->radius+b.body->radius)))
            throw std::invalid_argument("WHFast requires separated, non-crossing orbits");
    }
}
} // namespace planet_sandbox
