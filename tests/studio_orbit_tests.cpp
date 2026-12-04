#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/project_recovery.h"
#include "planet_sandbox/solar_system.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
using namespace planet_sandbox;
static void dated_predictions_stop_at_the_end_of_the_year() {
    std::stringstream saved;
    write_project(saved,make_observed_year_project());
    const auto project=read_project(saved);
    assert(project.bodies.front().parent_id.empty());
    for(std::size_t i=1;i<project.bodies.size();++i)assert(project.bodies[i].parent_id=="sun");
    auto legacy=nlohmann::json::parse(project_document(project));
    legacy.erase("schema_version");
    for(auto& body:legacy["bodies"])body.erase("parent_id");
    const auto imported=project_from_document(legacy.dump());
    for(std::size_t i=1;i<imported.bodies.size();++i)assert(imported.bodies[i].parent_id=="sun");
    Simulation start(project);
    const auto forecast=predict_orbit(start,95,256);
    assert(std::any_of(forecast.events.begin(),forecast.events.end(),[](const OrbitEvent& event) {
        return event.kind==OrbitEventKind::Periapsis && event.body=="mercury" && event.other=="sun";
    }));
    StudioState state(project,"observed-orbit-tool-test.json");
    state.selected=3;
    state.session.begin_simulation();
    state.session.seek(360);
    const auto wait_for_prediction=[&] {
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(!state.prediction && std::chrono::steady_clock::now()<deadline) {
            update_studio_prediction(state);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        assert(state.prediction);
        assert(state.prediction->snapshot.time==365);
        assert(state.session.snapshot().time<=365);
    };
    // The default eight-day horizon crosses the dated simulation's boundary.
    const auto near_end=state.session.predict(8,8);
    assert(near_end.snapshot.time==365 && state.session.snapshot().time==360);
    wait_for_prediction();
    assert(state.session.snapshot().time==360);
    assert(state.prediction->trails.front().points.size()>1);

    state.session.seek(365);
    const auto terminal=state.session.predict(8,8);
    assert(terminal.snapshot.time==365 && terminal.events.empty());
    assert(terminal.trails.size()==terminal.snapshot.bodies.size());
    for(const auto& trail:terminal.trails)assert(trail.points.size()==1);
    update_studio_prediction(state);
    wait_for_prediction();
    assert(state.prediction->events.empty());
    for(const auto& trail:state.prediction->trails)assert(trail.points.size()==1);
    const auto key=state.prediction_key;
    update_studio_prediction(state);
    assert(state.prediction && state.prediction_key==key && !state.prediction_job.valid());
}
int main() {
    dated_predictions_stop_at_the_end_of_the_year();
    StudioState state(make_solar_system_project(),"orbit-tool-test.json");state.selected=3;
    state.session.begin_simulation();state.session.set_playing(false);
    state.render.width=320;state.render.height=240;
    state.velocity_tool=true;
    auto input=make_studio_render_input(state);auto frame=render_studio_frame(state,input);
    auto handle=studio_velocity_handle(state,input,frame);
    assert(handle);
    const auto world=studio_orbit_world(input,frame,handle->tip);
    assert(world);
    assert(begin_studio_velocity_drag(state,input,frame,handle->tip));
    assert(move_studio_velocity_drag(state,input,frame,{handle->tip.x+15,handle->tip.y+8}));
    assert(std::hypot(state.pending_delta.x,state.pending_delta.y)>0);
    finish_studio_velocity_drag(state,true);
    assert(state.session.project().experiment && state.session.project().experiment->impulses.size()==1);
    assert(!state.velocity_drag && state.history.dirty());
    state.inspect_pixel=true;
    input=make_studio_render_input(state);
    assert(!begin_studio_velocity_drag(state,input,frame,handle->tip));
    state.inspect_pixel=false;state.session.set_playing(true);
    assert(!studio_velocity_handle(state,input,frame));
    state.session.set_playing(false);
    state.pending_delta={.1,0};
    for(int i=0;i<1000 && !state.prediction;++i) {update_studio_prediction(state);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
    assert(state.prediction);
    const auto before=state.session.snapshot();
    assert(state.prediction->snapshot.time>before.time);
    assert(state.session.snapshot().time==before.time);
    const auto dir=std::filesystem::temp_directory_path()/"planet-studio-orbit-test";
    std::filesystem::create_directories(dir);
    const auto path=dir/"experiment.json";
    std::snprintf(state.path.data(),state.path.size(),"%s",path.string().c_str());
    state.session.seek(2);
    assert(save_studio_document(state));
    StudioState loaded(open_studio_project(path,false),path.string());
    assert(loaded.session.mode()==SessionMode::Simulate && !loaded.session.playing());
    assert(std::abs(loaded.session.snapshot().time-2)<1e-12);
    assert(loaded.session.project().experiment->impulses.size()==1);
    Project invalid;invalid.bodies={{"a","A",2,.1,{0,0},{}},{"b","B",1,.1,{.3,0},{-1,0}}};
    invalid.experiment=ExperimentRun{1,1,{{1,"b",{0,1}}}};
    const auto bad=dir/"bad.json";atomic_write_document(bad,project_document(invalid));
    const auto original=project_document(state.session.project_for_save());
    assert(!load_studio_document(state,bad,true));
    assert(project_document(state.session.project_for_save())==original);
    assert(state.session.mode()==SessionMode::Simulate);
    invalid.experiment->playhead=0;
    atomic_write_document(bad,project_document(invalid));
    assert(!load_studio_document(state,bad,true));
    assert(project_document(state.session.project_for_save())==original);
    std::filesystem::remove(bad);
    initialize_studio_document(state);
    state.session.seek(3);state.pending_delta={.03,0};assert(commit_studio_impulse(state));
    shutdown_studio_document(state);
    assert(read_recovery(path));
    {
        StudioState recovered(open_studio_project(path,false),path.string());
        initialize_studio_document(recovered);
        assert(recovered.recovery_offer && restore_studio_draft(recovered));
        assert(recovered.session.project().experiment->impulses.size()==2);
        assert(std::abs(recovered.session.snapshot().time-3)<1e-12);
        assert(recovered.history.dirty() && save_studio_document(recovered));
        recovered.session.set_playing(true);recovered.session.advance(.05);
        shutdown_studio_document(recovered);
        const auto closing=read_recovery(path);assert(closing);
        assert(std::abs(project_from_document(closing->document).experiment->playhead-3.05)<1e-10);
        assert(save_studio_document(recovered));
    }
    {
        RecoveryWriter writer;writer.submit(path,project_document(state.session.project_for_save()),project_document(invalid));writer.flush();
        StudioState guarded(open_studio_project(path,false),path.string());initialize_studio_document(guarded);
        const auto original=project_document(guarded.session.project_for_save());
        const auto saved=guarded.history.saved_document();
        assert(guarded.recovery_offer);
        assert(!restore_studio_draft(guarded));
        assert(project_document(guarded.session.project_for_save())==original);
        assert(guarded.history.saved_document()==saved && !guarded.history.dirty());
        writer.clear(path);
    }
    {
        ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1280,800};io.DeltaTime=1.f/60;
        unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
        const auto input=make_studio_render_input(state);const auto frame=render_studio_frame(state,input);
        const auto draw=[&]{ImGui::NewFrame();draw_studio(state,1,input,frame,false);ImGui::Render();};
        draw();draw();
        ImGuiWindow* sidebar=nullptr;
        for(ImGuiWindow* window:ImGui::GetCurrentContext()->Windows)
            if(std::string(window->Name).find("##sidebar")!=std::string::npos)sidebar=window;
        assert(sidebar);
        ImGui::ActivateItemByID(sidebar->GetID("Load"));draw();
        assert(state.pending_load); // paused experiment can open the load/discard prompt
        ImGui::DestroyContext();
    }
    std::filesystem::remove(path);std::filesystem::remove(dir);
    std::cout<<"Studio orbit gestures and persistence passed\n";
}
