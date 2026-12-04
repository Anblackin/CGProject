#include "planet_sandbox/reference_validation.h"
#include "planet_sandbox/celestial_dynamics.h"
#include "planet_sandbox/solar_system.h"
#include <algorithm>
#include <cmath>
namespace planet_sandbox {
namespace {
#include "observed_year_data.inc"
double distance(WorldVec3 a,WorldVec3 b){return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);}
}
bool matches_observed_initial_conditions(const Project& p) {
    const auto reference=make_observed_year_project();
    if(p.units!=SimulationUnits::Astronomical||p.bodies.size()!=9||p.epoch_jd!=reference.epoch_jd||p.duration_days!=365||
       gravitational_constant(p)!=gravitational_constant(reference)||p.experiment)return false;
    for(const auto& b:reference.bodies) {
        const auto found=std::find_if(p.bodies.begin(),p.bodies.end(),[&](const auto& a){return a.id==b.id;});
        if(found==p.bodies.end()||found->mass!=b.mass||found->radius!=b.radius||found->test_particle!=b.test_particle||distance(found->position,b.position)>1e-15||
           distance(found->velocity,b.velocity)>1e-15)return false;
    }
    return true;
}
ReferenceValidation validate_observed_trajectory(const Project& p) {
    ReferenceValidation out;
    if(!matches_observed_initial_conditions(p)) {
        out.explanation="The bundled reference uses unchanged Horizons initial conditions, masses and epoch. This design is a different physical experiment.";
        return out;
    }
    out.applicable=true;
    out.explanation="Quarterly Horizons residuals include model simplification. Separation from tighter IAS15 estimates numerical sensitivity; it is not an independent ephemeris or an exact error bound.";
    auto precise=p;precise.integrator.kind=IntegratorKind::IAS15;
    precise.integrator.tolerance=std::min(1e-12,p.integrator.tolerance*.01);
    Simulation simulation(p),check(precise);
    for(int sample=0;sample<5;++sample) {
        const double time=observed_reference_days[sample];simulation.advance_to(time);check.advance_to(time);
        const auto state=simulation.snapshot(),tight=check.snapshot();
        const auto reference=make_observed_year_project();
        for(int i=0;i<9;++i) {
            const auto& id=reference.bodies[i].id;
            const auto b=std::find_if(state.bodies.begin(),state.bodies.end(),[&](const auto& a){return a.id==id;});
            const auto c=std::find_if(tight.bodies.begin(),tight.bodies.end(),[&](const auto& a){return a.id==id;});
            if(b==state.bodies.end()||c==tight.bodies.end()) {
                out.applicable=false;out.residuals.clear();
                out.explanation="A reference body is absent after integration; this trajectory cannot be compared with the unchanged reference catalog.";
                return out;
            }
            const auto& expected=observed_reference_positions[sample][i];
            ReferenceResidual residual{id,time,distance(b->position,{expected[0],expected[1],expected[2]})*astronomical_unit_km,
                distance(b->position,c->position)*astronomical_unit_km};
            out.maximum_position_error_km=std::max(out.maximum_position_error_km,residual.position_error_km);
            out.maximum_numerical_difference_km=std::max(out.maximum_numerical_difference_km,residual.numerical_difference_km);
            out.residuals.push_back(residual);
        }
    }
    return out;
}
} // namespace planet_sandbox
