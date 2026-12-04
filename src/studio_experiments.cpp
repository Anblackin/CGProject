#include "planet_sandbox/studio_theme.h"
#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/solar_system.h"
#include "planet_sandbox/numerical_diagnostics.h"
#include <algorithm>
#include <chrono>
#include <exception>
#include <sstream>

namespace planet_sandbox {
namespace {
std::string document(const Project& p){std::ostringstream s;write_project(s,p);return s.str();}
void reset_experiment_view(StudioState& s) {
    s.camera_transition.reset();s.collision_replay.reset();s.design_view=false;
    s.compare_modes=s.inspect_pixel=s.compare_design=s.compare_baseline=false;
    s.pixel_tab_active=false;s.local_extent=0;s.follow_selected=false;s.simulation_follow_id.clear();
    s.render.camera={};s.render.camera.zoom=.55;s.render.true_scale=false;
    s.render.eclipses=true;s.render.celestial_sky=true;s.pending_delta={};
    s.prediction.reset();s.prediction_key.clear();s.velocity_drag.reset();
    s.mission_assessment.reset();s.mission_assessment_document.clear();s.reference_validation.reset();
    ++s.scene_generation;
}
}
void configure_studio_mission_view(StudioState& s) {
    if(s.session.project().mission_id.empty())return;
    reset_experiment_view(s);s.velocity_tool=true;
    const auto& bodies=s.session.project().bodies;
    const auto probe=std::find_if(bodies.begin(),bodies.end(),[](const auto& b){return b.id=="probe";});
    if(probe!=bodies.end())s.selected=int(probe-bodies.begin());
    s.timeline_horizon=mission_definition(s.session.project().mission_id).window_end;
    if(s.session.project().mission_id=="jupiter-flyby") {
        s.local_extent=.18;s.render.camera.zoom=1;
        const auto snapshot=s.session.snapshot();
        const auto host=std::find_if(snapshot.bodies.begin(),snapshot.bodies.end(),[](const auto& b){return b.id=="jupiter";});
        if(host!=snapshot.bodies.end())s.render.camera.target=host->position;
    }
}
bool start_studio_mission(StudioState& s,const std::string& id,bool example_solution) {
    if(s.session.playing()||s.camera_transition||s.demos.active()!=DemoPreset::None)return false;
    try {
        auto p=make_experiment_mission(id);
        if(example_solution)p.experiment=ExperimentRun{1,0,mission_example_solution(id)};
        SandboxSession candidate(p);
        if(s.session.project().mission_id.empty()) {
            s.experiment_system=StudioState::SceneSession{std::move(s.session),s.render,s.selected,s.theoretical_project};
        }
        s.suspended_experiment.reset();
        s.history.finish();s.history.record(p,"Start experiment task","probe");s.history.finish();
        s.session=std::move(candidate);s.document_revision=s.session.project_revision();s.last_document_edit=s.document_clock;
        configure_studio_mission_view(s);
        s.notice=example_solution?"Example burn loaded. Play or seek to the end of the task to inspect the result.":"Task ready. Pause, aim the probe velocity and coast under gravity.";
        return true;
    }catch(const std::exception& e){s.notice=e.what();return false;}
}
bool leave_studio_mission(StudioState& s) {
    if(s.session.project().mission_id.empty() || s.camera_transition)return false;
    s.session.set_playing(false);
    s.session.checkpoint_experiment();
    s.suspended_experiment=StudioState::SceneSession{std::move(s.session),s.render,s.selected,s.theoretical_project,
        s.local_extent,s.follow_selected,s.simulation_follow_id,s.overview};
    if(s.experiment_system) {
        s.session=std::move(s.experiment_system->session);
        s.render=s.experiment_system->render;s.selected=s.experiment_system->selected;
        s.theoretical_project=std::move(s.experiment_system->theoretical_project);
        s.experiment_system.reset();
    }else {
        s.session=SandboxSession(make_solar_system_project());s.selected=3;
        s.render=RenderConfig{};s.render.camera.zoom=.55;s.theoretical_project.reset();
    }
    s.session.set_playing(false);
    const auto render=s.render;
    reset_experiment_view(s);s.render=render;
    s.velocity_tool=false;s.overview=StudioOverview::FullSystem;
    s.render.camera={};s.render.camera.zoom=.55;initialize_studio_presentation(s);
    s.workspace=StudioWorkspace::Explore;s.inspector_open=false;s.inspector_tab_request=0;
    s.select_pixel_tab=false;s.saved_view.reset();s.body_filter.fill(0);
    s.history.finish();s.history.record(s.session.project_for_save(),"Return to system");s.history.finish();
    s.document_revision=s.session.project_revision();s.last_document_edit=s.document_clock;
    s.notice="System restored. Resume experiment to continue the task.";
    return true;
}
bool resume_studio_mission(StudioState& s) {
    if(!s.suspended_experiment || s.camera_transition || !s.session.project().mission_id.empty())return false;
    if(s.demos.active()!=DemoPreset::None)exit_studio_preset(s);
    s.session.set_playing(false);
    s.experiment_system=StudioState::SceneSession{std::move(s.session),s.render,s.selected,s.theoretical_project};
    s.session=std::move(s.suspended_experiment->session);
    auto saved=std::move(*s.suspended_experiment);
    s.suspended_experiment.reset();
    configure_studio_mission_view(s);s.render=saved.render;
    s.selected=saved.selected;s.theoretical_project=std::move(saved.theoretical_project);
    s.local_extent=saved.local_extent;s.follow_selected=saved.follow_selected;
    s.simulation_follow_id=std::move(saved.simulation_follow_id);s.overview=saved.overview;
    s.workspace=StudioWorkspace::Experiment;s.inspector_open=true;s.inspector_tab_request=1;
    s.history.finish();s.history.record(s.session.project_for_save(),"Resume experiment","probe");s.history.finish();
    s.document_revision=s.session.project_revision();s.last_document_edit=s.document_clock;
    s.notice="Experiment resumed at the paused time.";return true;
}
bool set_studio_integrator(StudioState& s,IntegratorSettings settings) {
    if(s.session.mode()!=SessionMode::Design||s.camera_transition)return false;
    try {
        auto p=s.session.project();p.integrator=settings;
        validate_project(p);Simulation verify(p);
        if(!apply_studio_edit(s,std::move(p),"Change integrator"))return false;
        s.notice="Integrator changed. The next simulation starts from the initial state.";return true;
    }catch(const std::exception& e){s.notice=e.what();return false;}
}
void update_studio_experiment_assessment(StudioState& s) {
    if(s.reference_validation_job.valid()&&s.reference_validation_job.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto result=s.reference_validation_job.get();
            if(s.reference_validation_document==document(s.session.project()))s.reference_validation=std::move(result);
        }catch(const std::exception& e){s.notice=e.what();}
    }
    if(s.reference_validation && s.reference_validation_document!=document(s.session.project()))s.reference_validation.reset();
    if(s.mission_assessment_job.valid()&&s.mission_assessment_job.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto result=s.mission_assessment_job.get();
            if(!s.session.project().mission_id.empty()&&s.mission_assessment_running==document(s.session.project_for_save())) {
                s.mission_assessment=std::move(result);s.mission_assessment_document=s.mission_assessment_running;
            }
        }catch(const std::exception& e){s.notice=e.what();}
    }
    if(s.session.project().mission_id.empty()){s.mission_assessment.reset();s.mission_assessment_document.clear();return;}
    const auto p=s.session.project_for_save();const auto key=document(p);
    if(s.mission_assessment_document!=key)s.mission_assessment.reset();
    if(s.session.playing()||s.mission_assessment_job.valid()||s.mission_assessment_document==key)return;
    s.mission_assessment_running=key;
    s.mission_assessment_job=std::async(std::launch::async,[p]{return assess_experiment_mission(p);});
}
void draw_studio_experiment_controls(StudioState& s) {
    if(!s.session.project().mission_id.empty())ImGui::SetNextItemOpen(true,ImGuiCond_Once);
    if(ImGui::CollapsingHeader("Experiment tasks")) {
        ImGui::TextWrapped("Free exploration remains available. Tasks use massless probes and instantaneous velocity changes, then gravity-only coasting.");
        for(const auto& task:experiment_missions()) {
            ImGui::PushID(task.id.c_str());
            ImGui::BeginDisabled(s.session.playing()||s.camera_transition.has_value()||s.demos.active()!=DemoPreset::None);
            if(ImGui::Button(task.title.c_str()))start_studio_mission(s,task.id);
            ImGui::SameLine();if(ImGui::SmallButton("Example"))start_studio_mission(s,task.id,true);
            ImGui::EndDisabled();ImGui::PopID();
        }
        if(!s.session.project().mission_id.empty()) {
            const auto& def=mission_definition(s.session.project().mission_id);
            ImGui::Separator();ImGui::TextWrapped("%s",def.objective.c_str());
            ImGui::TextWrapped("%s",def.allowed_actions.c_str());
            if(s.mission_assessment) {
                const auto& result=*s.mission_assessment;
                const char* status=result.outcome==MissionOutcome::Succeeded?"Target reached":result.outcome==MissionOutcome::Failed?"Target missed":"In progress";
                ImGui::TextColored(result.outcome==MissionOutcome::Succeeded?ImVec4{.4f,.9f,.6f,1}:ImVec4{.95f,.8f,.4f,1},"%s",status);
                ImGui::TextWrapped("%s",result.explanation.c_str());
                if(def.id=="orbit-change")ImGui::Text("Peri / apo: %.5f / %.5f AU",result.periapsis,result.apoapsis);
                else if(result.closest_distance<1e50)ImGui::Text("Closest: %.6f AU at day %.2f",result.closest_distance,result.closest_time);
                if(def.id=="jupiter-flyby")ImGui::Text("Turn %.2f deg; energy gain %.4e",result.turn_degrees,result.energy_gain);
            } else ImGui::TextWrapped(s.session.playing()?"Pause to evaluate the trajectory.":"Evaluating trajectory...");
            if(s.session.mode()==SessionMode::Simulate) {
                ImGui::BeginDisabled(s.session.playing());
                if(ImGui::Button("Coast to task end")){s.session.seek(def.window_end);++s.scene_generation;}
                ImGui::EndDisabled();
            }
        }
    }
    if(ImGui::CollapsingHeader("Numerical method")) {
        const auto& current=s.session.project().integrator;
        ImGui::Text("Integrator: %s",current.kind==IntegratorKind::IAS15?"IAS15 (adaptive)":"WHFast (fixed step)");
        if(!s.integrator_draft_open){s.integrator_draft=current;s.integrator_draft_open=true;}
        ImGui::BeginDisabled(s.session.mode()!=SessionMode::Design||s.camera_transition.has_value());
        int method=s.integrator_draft.kind==IntegratorKind::WHFast?1:0;
        if(ImGui::Combo("Method",&method,"IAS15\0WHFast\0"))s.integrator_draft.kind=method?IntegratorKind::WHFast:IntegratorKind::IAS15;
        ImGui::InputDouble("Fixed step",&s.integrator_draft.timestep,.01,.1,"%.6g");
        ImGui::InputDouble("IAS15 tolerance",&s.integrator_draft.tolerance,0,0,"%.2e");
        if(ImGui::Button("Apply and restart initial state"))set_studio_integrator(s,s.integrator_draft);
        ImGui::EndDisabled();
        ImGui::TextWrapped("Change methods in Design. WHFast supports separated, low-eccentricity primary-centered systems; use IAS15 for encounters and missions.");
    }else s.integrator_draft_open=false;
    if(ImGui::CollapsingHeader("Visual diagnosis")) {
        ImGui::Checkbox("Direct shadows",&s.render.shadows);
        ImGui::Checkbox("Texture fine detail",&s.render.high_frequency);
        ImGui::Checkbox("Paused viewing history",&s.render.temporal_view);
        ImGui::TextWrapped("Keep the same camera and paused time, change one factor, then inspect the recorded light samples. A changed image alone does not identify a unique cause.");
    }
}
void draw_studio_confidence(StudioState& s) {
    if(!ImGui::CollapsingHeader("Physical diagnostics"))return;
    const auto d=s.session.diagnostics();
    ImGui::Text("Mechanical energy: %.8e",d.energy);
    ImGui::Text("Numerical energy drift: %.3e",d.energy_drift);
    ImGui::Text("Scaled energy drift: %.3e",d.relative_energy_drift);
    ImGui::Text("Impulse / collision change: %.3e / %.3e",d.impulse_energy,d.collision_energy);
    ImGui::Text("Angular momentum: %.3e, %.3e, %.3e",d.angular_momentum.x,d.angular_momentum.y,d.angular_momentum.z);
    ImGui::Text("Angular residual: %.3e",d.angular_drift);
    ImGui::Text("Barycenter: %.6g, %.6g, %.6g",d.center_of_mass.x,d.center_of_mass.y,d.center_of_mass.z);
    ImGui::Text("Barycenter ballistic residual: %.3e",d.com_drift);
    ImGui::TextWrapped("Drift excludes accounted impulses and merges. Energy is scaled by kinetic plus absolute potential energy, including near-zero total energy. Massless probes carry no system energy or momentum.");
    const bool applicable=matches_observed_initial_conditions(s.session.project());
    ImGui::BeginDisabled(!applicable||s.reference_validation_job.valid());
    if(ImGui::Button("Compare independent Horizons epochs")) {
        const auto p=s.session.project();s.reference_validation_document=document(p);s.reference_validation.reset();
        s.reference_validation_job=std::async(std::launch::async,[p]{return validate_observed_trajectory(p);});
    }
    ImGui::EndDisabled();
    if(!applicable)ImGui::TextWrapped("Reference comparison is available for the unchanged dated initial states. DIY variants require their own reference.");
    if(s.reference_validation) {
        ImGui::Text("Largest reference residual: %.3f km",s.reference_validation->maximum_position_error_km);
        ImGui::Text("Tighter IAS15 separation: %.6f km",s.reference_validation->maximum_numerical_difference_km);
        ImGui::TextWrapped("%s",s.reference_validation->explanation.c_str());
    }
}
} // namespace planet_sandbox
