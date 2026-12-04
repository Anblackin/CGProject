#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/solar_system.h"
#include <imgui_internal.h>
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include "studio_test_ui.h"
using namespace planet_sandbox;
static ImGuiWindow* child(const char* name) {
    for(auto* w:GImGui->Windows)if(std::strstr(w->Name,name)&&w->Active)return w;
    return nullptr;
}
int main() {
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;
    io.DisplaySize={1440,900};io.DeltaTime=1.f/60;
    unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    StudioState state(make_solar_system_project(),"shell-test.json");
    state.render.width=64;state.render.height=48;
    const auto draw=[&] {
        const auto input=make_studio_render_input(state);const auto frame=render_studio_frame(state,input);
        ImGui::NewFrame();draw_studio(state,1,input,frame,false);ImGui::Render();
    };
    draw();draw();
    assert(child("/##scene_") && !child("/##inspector_"));
    assert(child("/##scene_")->Pos.x==0 && child("/##scene_")->Pos.y==0);
    assert(child("/##scene_")->Size.x==io.DisplaySize.x && child("/##scene_")->Size.y==io.DisplaySize.y);
    assert(child("/##transport_"));
    assert(child("/##scene_")->Size.x>io.DisplaySize.x*.7);
    assert(child("/##transport_")->Pos.y>io.DisplaySize.y*.7);
    auto* sidebar=child("/##sidebar_");assert(sidebar);
    ImGui::ActivateItemByID(sidebar->GetID("Bodies"));draw();draw();
    assert(!state.show_featured);
    ImGui::ActivateItemByID(sidebar->GetID("Featured"));draw();draw();
    assert(state.show_featured);
    auto* objects=child("/##objects_");assert(objects);
    ImGui::ActivateItemByID(objects->GetID("earth-story"));draw();draw();
    assert(state.demos.active()==DemoPreset::EarthTerrain && state.design_view);
    exit_studio_preset(state);draw();draw();
    select_studio_workspace(state,StudioWorkspace::Experiment);draw();draw();
    assert(child("/##inspector_") && state.inspector_open);
    state.session.begin_simulation();state.session.set_playing(false);draw();draw();
    auto* transport=child("/##transport_");assert(transport);
    ImGui::ActivateItemByID(transport->GetID("Play"));draw();
    assert(state.session.playing());
    select_studio_workspace(state,StudioWorkspace::Analyze);draw();draw();
    assert(!state.session.playing() && state.inspect_pixel && state.pixel_tab_active);
    select_studio_workspace(state,StudioWorkspace::Explore);draw();draw();
    assert(!state.inspect_pixel&&!state.compare_modes&&!state.pixel_tab_active&&!child("/##inspector_"));
    const auto position=state.render.camera.target;
    io.DisplaySize={960,640};state.navigation_open=false;draw();draw();
    assert(child("/##scene_")->Size.x>800);
    assert(state.render.camera.target.x==position.x&&state.render.camera.target.z==position.z);
    // The scene remains behind the navigation and real mouse input reaches it.
    auto* header=child("/##header_");assert(header);
    const float tab_x=header->WorkRect.Min.x+ImGui::CalcTextSize("PLANET STUDIO").x+28+41;
    const float tab_y=header->WorkRect.Min.y+ImGui::GetFrameHeight()/2;
    const auto click=[&](float x,float y) {
        io.AddMousePosEvent(x,y);draw();io.AddMouseButtonEvent(0,true);draw();
        io.AddMouseButtonEvent(0,false);draw();
    };
    click(tab_x+92,tab_y);
    assert(state.workspace==StudioWorkspace::Experiment);
    click(tab_x,tab_y);
    assert(state.workspace==StudioWorkspace::Explore);
    state.settings_open=true;draw();draw();
    ImGui::NewFrame();ImGui::LogToBuffer();
    const auto settings_input=make_studio_render_input(state);
    const auto settings_frame=render_scene(settings_input.project,settings_input.snapshot,settings_input.config);
    draw_studio(state,1,settings_input,settings_frame,false);
    const std::string settings_text=GImGui->LogBuffer.c_str();ImGui::LogFinish();ImGui::Render();
    assert(settings_text.find("Simulation mode")!=std::string::npos);
    state.settings_open=false;draw();
    select_studio_workspace(state,StudioWorkspace::Analyze);state.compare_modes=true;
    draw();draw();
    auto* scene=child("/##scene_");auto* inspector=child("/##inspector_");assert(scene&&inspector);
    const auto right_control=studio_test_item_rect(draw,scene,scene->GetID("Right"));
    assert(right_control.Max.x<inspector->Pos.x);
    const auto difference_control=studio_test_item_rect(draw,scene,scene->GetID("Find difference"));
    assert(difference_control.Max.x<inspector->Pos.x);
    const auto canvas=studio_test_item_rect(draw,scene,scene->GetID("##scene-interaction"));
    assert(canvas.Min.x>child("/##sidebar_")->Pos.x+child("/##sidebar_")->Size.x);
    assert(canvas.Max.x<inspector->Pos.x);
    const auto x=canvas.Min.x+canvas.GetWidth()*.75f,y=canvas.GetCenter().y;
    click(x,y);
    assert(state.selected_pixel_x>=state.render.width/2);
    select_studio_workspace(state,StudioWorkspace::Explore);draw();draw();
    // A blocked recovery draft must retain its error and explicit discard action
    // after moving project management from the sidebar into the File menu.
    state.recovery_error="Unreadable recovery test";state.recovery_blocked=true;
    auto* root=child("/##header_");assert(root);
    ImGui::ActivateItemByID(root->GetID("File"));draw();draw();
    const auto input=make_studio_render_input(state);const auto frame=render_scene(input.project,input.snapshot,input.config);
    ImGui::NewFrame();ImGui::LogToBuffer();draw_studio(state,1,input,frame,false);
    const std::string text=GImGui->LogBuffer.c_str();ImGui::LogFinish();ImGui::Render();
    assert(text.find("Unreadable recovery test")!=std::string::npos);
    assert(text.find("Discard unreadable draft")!=std::string::npos);
    ImGui::DestroyContext();std::cout<<"Workspace shell, viewport and bottom transport passed\n";
}
