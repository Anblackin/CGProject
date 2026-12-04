#include "planet_sandbox/experiment_missions.h"
#include "planet_sandbox/reference_validation.h"
#include "planet_sandbox/session.h"
#include "planet_sandbox/solar_system.h"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace planet_sandbox;
namespace {
Project benchmark_system() {
    Project p;p.bodies={{"sun","Sun",1,.001,{0,0},{0,0}},
        {"inner","Inner",.001,.0001,{.8,0},{0,std::sqrt(1.001*1.2/.8)}},
        {"outer","Outer",.001,.0001,{3,0},{0,std::sqrt(1.001/3)}}};return p;
}
}
int main(int argc,char** argv) {
    try {
        if(argc!=3||std::string(argv[1])!="--output-dir") {
            std::cout<<"Usage: planet_experiment_export --output-dir NEW_DIRECTORY\n";return argc==2&&std::string(argv[1])=="--help"?0:1;
        }
        const auto path=std::filesystem::u8path(argv[2]);
        if(std::filesystem::exists(path))throw std::invalid_argument("Output directory already exists");
        std::filesystem::create_directories(path);
        nlohmann::json summary;
        std::ofstream residual_file(path/"reference-residuals.csv");
        residual_file<<"day,body,position_error_km,tighter_ias15_separation_km\n";
        const auto comparison=validate_observed_trajectory(make_observed_year_project());
        for(const auto& r:comparison.residuals)residual_file<<r.day<<','<<r.body<<','<<r.position_error_km<<','<<r.numerical_difference_km<<'\n';
        summary["reference"]={{"max_position_error_km",comparison.maximum_position_error_km},
            {"max_numerical_separation_km",comparison.maximum_numerical_difference_km},{"interpretation",comparison.explanation}};
        summary["missions"]=nlohmann::json::array();
        for(const auto& def:experiment_missions()) {
            auto p=make_experiment_mission(def.id);p.experiment=ExperimentRun{1,0,mission_example_solution(def.id)};
            SandboxSession s(p);s.seek(def.window_end);p=s.project_for_save();
            const auto result=assess_experiment_mission(p);
            std::ofstream project_file(path/(def.id+".json"));write_project(project_file,p);
            summary["missions"].push_back({{"id",def.id},{"succeeded",result.outcome==MissionOutcome::Succeeded},
                {"closest_distance_au",result.closest_distance<1e50?nlohmann::json(result.closest_distance):nlohmann::json(nullptr)},
                {"turn_degrees",result.turn_degrees},{"periapsis_au",result.periapsis},{"apoapsis_au",result.apoapsis},
                {"specific_energy_gain",result.energy_gain},{"assessment",result.explanation}});
        }
        std::ofstream cost(path/"integrator-comparison.csv");
        cost<<"integrator,timestep,tolerance,duration,elapsed_ms,max_position_separation,scaled_energy_drift\n";
        auto baseline=benchmark_system();baseline.integrator.tolerance=1e-13;
        Simulation exact(baseline);exact.advance_to(100);const auto expected=exact.snapshot();
        for(int method=0;method<4;++method) {
            auto p=benchmark_system();p.integrator.kind=method<2?IntegratorKind::IAS15:IntegratorKind::WHFast;
            p.integrator.tolerance=method==0?1e-9:1e-12;p.integrator.timestep=method==2?.04:.01;
            const auto begin=std::chrono::steady_clock::now();Simulation s(p);s.advance_to(100);
            const auto finish=std::chrono::steady_clock::now();const auto state=s.snapshot();double error=0;
            for(std::size_t i=0;i<state.bodies.size();++i)error=std::max(error,std::hypot(
                state.bodies[i].position.x-expected.bodies[i].position.x,state.bodies[i].position.y-expected.bodies[i].position.y,
                state.bodies[i].position.z-expected.bodies[i].position.z));
            cost<<(method<2?"ias15":"whfast")<<','<<p.integrator.timestep<<','<<p.integrator.tolerance<<",100,"
                <<std::chrono::duration<double,std::milli>(finish-begin).count()<<','<<error<<','<<state.diagnostics.relative_energy_drift<<'\n';
        }
        summary["integrator_comparison"]="Separated three-body teaching system; IAS15 tolerance 1e-13 reference. Timing includes initialization, collision checks, diagnostics and trails; measurements depend on hardware.";
        std::ofstream report(path/"results.json");report<<summary.dump(2)<<'\n';
        if(!residual_file||!cost||!report)throw std::runtime_error("Could not write experiment outputs");
        std::cout<<"Reference residuals, solver comparison and replayable missions exported to "<<path.string()<<'\n';
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
