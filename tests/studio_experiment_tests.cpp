#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/solar_system.h"
#include <cassert>
#include <chrono>
#include <thread>
#include <sstream>
using namespace planet_sandbox;
int main() {
    StudioState s(make_solar_system_project(),"experiment.json");
    assert(start_studio_mission(s,"orbit-change",true));
    assert(s.session.mode()==SessionMode::Simulate && !s.session.playing());
    assert(s.session.project().mission_id=="orbit-change" && s.session.project().experiment);
    assert(s.session.project().bodies[s.selected].id=="probe");
    s.session.seek(60);
    for(int i=0;i<5000&&!s.mission_assessment;++i) {
        update_studio_experiment_assessment(s);std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    assert(s.mission_assessment && s.mission_assessment->outcome==MissionOutcome::Succeeded);
    s.session.seek(0);update_studio_experiment_assessment(s);
    assert(!s.mission_assessment || s.mission_assessment->assessed_time==0);
    IntegratorSettings settings;settings.kind=IntegratorKind::IAS15;settings.tolerance=1e-11;
    assert(!set_studio_integrator(s,settings));
    s.session.return_to_design();assert(set_studio_integrator(s,settings));
    assert(s.session.project().integrator.tolerance==1e-11);
    std::stringstream saved;write_project(saved,s.session.project_for_save());
    StudioState restored(read_project(saved),"restored-experiment.json");
    assert(restored.session.project().mission_id=="orbit-change");
    assert(!restored.render.true_scale && restored.session.project().bodies[restored.selected].id=="probe");
    StudioState coast(make_experiment_mission("mars-approach"),"coast-recovery.json");
    coast.session.seek(12);
    update_studio_document(coast,1.1);
    const auto draft=project_from_document(coast.history.current_document());
    assert(draft.mission_playhead==12 && !draft.experiment);
    coast.session.set_playing(true);coast.session.advance(.1);update_studio_document(coast,1.1);
    const auto moving=project_from_document(coast.history.current_document());
    assert(moving.mission_playhead==coast.session.snapshot().time);
}
