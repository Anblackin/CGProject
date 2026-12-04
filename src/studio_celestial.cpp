#include "planet_sandbox/studio_theme.h"
#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/solar_system.h"
#include "planet_sandbox/celestial_dynamics.h"
#include <algorithm>
#include <cmath>
namespace planet_sandbox {
bool apply_studio_celestial_preset(StudioState& s,int preset) {
    if(s.session.mode()!=SessionMode::Design||s.camera_transition)return false;
    auto p=make_physical_solar_system_project(true);
    if(preset>=1) {
        const std::string host=preset==2?"jupiter":"earth";
        p.bodies.erase(std::remove_if(p.bodies.begin(),p.bodies.end(),[&](const auto& b){return b.id!="sun"&&b.id!=host&&b.parent_id!=host;}),p.bodies.end());
        if(preset==3||preset==2) {
            auto primary=std::find_if(p.bodies.begin(),p.bodies.end(),[&](const auto& b){return b.id==host;});
            const auto prior=primary->position,velocity=primary->velocity;
            for(auto& b:p.bodies)if(b.parent_id==host) {
                b.position={b.position.x-prior.x+(preset==2?5.2:1),b.position.y-prior.y,b.position.z-prior.z};
                b.velocity={b.velocity.x-velocity.x,b.velocity.y-velocity.y+std::sqrt(gravitational_constant(p)/(preset==2?5.2:1)),b.velocity.z-velocity.z};
            }
            const auto satellite=std::find_if(p.bodies.begin(),p.bodies.end(),[&](const auto& b){return b.id==(preset==2?"io":"moon");});
            primary->position={preset==2?5.2:1,0,0};primary->velocity={0,std::sqrt(gravitational_constant(p)/primary->position.x),0};
            const double orbit=preset==2?.002819:.0024;
            satellite->position={primary->position.x-orbit,0,0};
            satellite->velocity={0,primary->velocity.y-std::sqrt(gravitational_constant(p)*primary->mass/orbit),0};
        }
    }
    if(!apply_studio_edit(s,std::move(p),"Three-dimensional scene preset"))return false;
    s.selected=0;for(std::size_t i=0;i<s.session.project().bodies.size();++i)
        if(s.session.project().bodies[i].id==(preset==2?"jupiter":"earth"))s.selected=int(i);
    s.render.true_scale=true;s.render.eclipses=true;s.render.celestial_sky=true;s.render.tone_mapping=true;
    s.render.exposure_ev=1;s.render.bloom=.15;s.render.temporal_view=true;
    s.design_view=false;s.follow_selected=false;s.local_extent=0;s.render.camera={};
    if(preset>=1) {
        const auto& selected=s.session.project().bodies[s.selected];
        s.local_extent=preset==1?.0035:selected.physical_radius*1.5;
        s.render.camera.target=selected.position;s.render.camera.zoom=1;
        s.render.camera.yaw=preset==1?0:-1.5707963267948966;s.render.camera.pitch=.08;
        if(preset!=1)s.render.camera.roll=-1.5707963267948966;
    }else s.render.camera.zoom=.55;
    ++s.scene_generation;s.notice="Physical model preset loaded. Save to keep this project.";return true;
}
void draw_studio_celestial_controls(StudioState& s) {
    const auto& project=s.session.project();const bool physical=project.units==SimulationUnits::Astronomical;
    if(ImGui::CollapsingHeader("3D scenes and optics")) {
        ImGui::BeginDisabled(s.session.mode()!=SessionMode::Design||s.camera_transition.has_value());
        if(ImGui::Button("3D solar system"))apply_studio_celestial_preset(s,0);
        if(ImGui::Button("Earth and Moon"))apply_studio_celestial_preset(s,1);
        if(ImGui::Button("Io shadow on Jupiter"))apply_studio_celestial_preset(s,2);
        if(ImGui::Button("Solar eclipse"))apply_studio_celestial_preset(s,3);
        ImGui::EndDisabled();
        if(ImGui::Checkbox("True physical sizes",&s.render.true_scale)) {
            s.local_extent=0;s.follow_selected=false;s.render.camera={};s.render.camera.zoom=.55;
            ++s.scene_generation;
        }
        ImGui::Checkbox("Finite-source eclipses",&s.render.eclipses);
        ImGui::Checkbox("Celestial star field",&s.render.celestial_sky);
        ImGui::Checkbox("Tone mapping",&s.render.tone_mapping);
        ImGui::Checkbox("Inverse-square sunlight",&s.render.photographic);
        float exposure=float(s.render.exposure_ev);if(ImGui::SliderFloat("Exposure EV",&exposure,-6,8))s.render.exposure_ev=exposure;
        float bloom=float(s.render.bloom);if(ImGui::SliderFloat("Sun halo",&bloom,0,1))s.render.bloom=bloom;
        ImGui::Checkbox("Stable viewing history",&s.render.temporal_view);
        ImGui::TextWrapped("History and halo are disabled in pixel analysis. Scaled views cast shadows using displayed sizes.");
        if(physical)ImGui::TextWrapped("AU / days / solar masses. Model orbits referenced to JD %.1f; not a date-specific ephemeris.",project.epoch_jd);
    }
    if(physical && ImGui::CollapsingHeader("Local view")) {
        if(ImGui::Button("Focus body"))focus_studio_selected(s);
        ImGui::SameLine();if(ImGui::Button("System view")){s.local_extent=0;s.follow_selected=false;s.render.camera={};s.render.camera.zoom=.55;}
        if(ImGui::Button("Parent and satellites")) {
            const auto& selected=project.bodies[s.selected];const std::string host=selected.parent_id!="sun"&&!selected.parent_id.empty()?selected.parent_id:selected.id;
            const auto snapshot=s.session.snapshot();const auto parent=std::find_if(snapshot.bodies.begin(),snapshot.bodies.end(),[&](const auto& b){return b.id==host;});
            if(parent!=snapshot.bodies.end()) {
                double extent=.0001;
                for(const auto& b:snapshot.bodies)if(b.parent_id==host)extent=std::max(extent,std::hypot(b.position.x-parent->position.x,b.position.y-parent->position.y,b.position.z-parent->position.z)*1.5);
                s.local_extent=extent;s.render.camera.target=parent->position;s.render.camera.zoom=1;
                const auto it=std::find_if(project.bodies.begin(),project.bodies.end(),[&](const auto& b){return b.id==host;});s.selected=int(it-project.bodies.begin());s.follow_selected=s.session.mode()==SessionMode::Simulate;
            }
        }
        ImGui::Checkbox("Follow selected body",&s.follow_selected);
    }
}
void draw_studio_orbital_editor(StudioState& s) {
    if(s.session.mode()!=SessionMode::Design)return;
    const auto& project=s.session.project();const auto& selected=project.bodies[s.selected];
    if(!project.flexible_catalog)return;
    if(ImGui::CollapsingHeader("Three-dimensional orbit")) {
        static OrbitalElements elements;static std::string error;
        ImGui::InputDouble("Semimajor axis",&elements.semimajor_axis,.001,.01,"%.6f");
        ImGui::InputDouble("Eccentricity",&elements.eccentricity,.01,.1,"%.4f");
        ImGui::InputDouble("Inclination deg",&elements.inclination_degrees,1,10);
        ImGui::InputDouble("Ascending node deg",&elements.ascending_node_degrees,1,10);
        ImGui::InputDouble("Periapsis deg",&elements.argument_of_periapsis_degrees,1,10);
        ImGui::InputDouble("Mean anomaly deg",&elements.mean_anomaly_degrees,1,10);
        ImGui::TextWrapped("Relative to parent: %s",selected.parent_id.c_str());
        if(ImGui::Button("Apply orbital elements"))try {
            const auto parent=std::find_if(project.bodies.begin(),project.bodies.end(),[&](const auto& b){return b.id==selected.parent_id;});
            if(parent==project.bodies.end())throw std::invalid_argument("Choose a body with a parent");
            const auto state=orbital_state(elements,gravitational_constant(project)*(selected.mass+parent->mass));auto p=project;auto& b=p.bodies[s.selected];
            b.position={parent->position.x+state.position.x,parent->position.y+state.position.y,parent->position.z+state.position.z};
            b.velocity={parent->velocity.x+state.velocity.x,parent->velocity.y+state.velocity.y,parent->velocity.z+state.velocity.z};
            apply_studio_edit(s,std::move(p),"Set orbital elements",selected.id);error.clear();
        }catch(const std::exception& e){error=e.what();}
        if(!error.empty())ImGui::TextWrapped("%s",error.c_str());
    }
    if(ImGui::CollapsingHeader("Rotation and size")) {
        auto p=project;auto& b=p.bodies[s.selected];bool changed=false;
        const bool astronomical=project.units==SimulationUnits::Astronomical;
        changed|=ImGui::InputDouble(astronomical?"Rotation period days":"Rotation period",&b.rotation_period,.01,1,"%.6f");
        changed|=ImGui::InputDouble("Axial tilt deg",&b.axial_tilt_degrees,1,10);
        changed|=ImGui::InputDouble("Spin phase deg",&b.spin_phase_degrees,1,10);
        changed|=ImGui::InputDouble(astronomical?"Physical radius AU":"Physical radius",&b.physical_radius,.000001,.00001,"%.9f");
        changed|=ImGui::InputDouble(astronomical?"Collision radius AU":"Collision radius",&b.radius,.000001,.00001,"%.9f");
        changed|=ImGui::InputDouble(astronomical?"Display radius AU":"Display radius",&b.display_radius,.0001,.001,"%.6f");
        if(changed)apply_studio_edit(s,std::move(p),"Rotation or size",selected.id,"rotation-size");
        ImGui::TextWrapped("Negative period means retrograde rotation. Display size does not change gravity or collisions.");
    }
}
}
