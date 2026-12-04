#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/project_recovery.h"
#include "planet_sandbox/solar_system.h"
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <imgui_internal.h>
using namespace planet_sandbox;
int main() {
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
        draw();draw();io.AddMousePosEvent(175,276);draw();
        io.AddMouseButtonEvent(0,true);draw();io.AddMouseButtonEvent(0,false);draw();
        assert(state.pending_load); // paused experiment can open the load/discard prompt
        ImGui::DestroyContext();
    }
    std::filesystem::remove(path);std::filesystem::remove(dir);
    std::cout<<"Studio orbit gestures and persistence passed\n";
}
