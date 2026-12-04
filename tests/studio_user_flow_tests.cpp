#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/studio_theme.h"
#include "planet_sandbox/solar_system.h"
#include "studio_test_ui.h"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <thread>

using namespace planet_sandbox;

// Use the shipped typography and real pointer events, including the frames
// between press and release, to exercise the desktop's overlapping panels.
struct UserFlow {
    StudioState state{make_solar_system_project(), "user-flow.json"};
    double now=0;
    UserFlow() {
        ImGui::CreateContext();
        auto& io=ImGui::GetIO();io.IniFilename=nullptr;
        io.DisplaySize={1440,900};io.DeltaTime=1.f/60;
        configure_studio_theme();
        state.render.width=96;state.render.height=60;
        draw();draw();
    }
    ~UserFlow(){ImGui::DestroyContext();}
    void draw() {
        now+=1./60;advance_studio(state,1./60);
        const auto input=make_studio_render_input(state);
        const auto& frame=update_studio_frame(state,input,now);
        ImGui::NewFrame();draw_studio(state,1,input,frame,false);ImGui::Render();
    }
    void settle(){for(int i=0;i<75;++i)draw();}
    ImRect rect(const char* leaf,const char* label) {
        auto* window=studio_test_window(leaf);assert(window);
        ImGuiID id=window->GetID(label);
        if(std::strcmp(leaf,"##inspector_")==0 && std::strcmp(label,"Show baseline")!=0) {
            const auto* tabs=GImGui->TabBars.GetByKey(window->GetID("##inspector-tabs"));assert(tabs);
            id=ImHashStr(label,0,tabs->SelectedTabId);
        }
        return studio_test_item_rect([&]{draw();},window,id);
    }
    void click(ImVec2 point) {
        auto& io=ImGui::GetIO();io.AddMousePosEvent(point.x,point.y);draw();
        io.AddMouseButtonEvent(0,true);draw();io.AddMouseButtonEvent(0,false);draw();draw();
    }
    void click(const char* leaf,const char* label){click(rect(leaf,label).GetCenter());}
    void key(ImGuiKey key,bool control=false,bool shift=false) {
        auto& io=ImGui::GetIO();io.AddKeyEvent(ImGuiMod_Ctrl,control);io.AddKeyEvent(ImGuiMod_Shift,shift);
        io.AddKeyEvent(key,true);draw();io.AddKeyEvent(key,false);
        io.AddKeyEvent(ImGuiMod_Ctrl,false);io.AddKeyEvent(ImGuiMod_Shift,false);draw();draw();
    }
    std::string text() {
        const auto input=make_studio_render_input(state);
        const auto& frame=update_studio_frame(state,input,now);
        ImGui::NewFrame();ImGui::LogToBuffer();draw_studio(state,1,input,frame,false);
        std::string result=GImGui->LogBuffer.c_str();ImGui::LogFinish();ImGui::Render();return result;
    }
};

static void catalog_search_matches_visible_names() {
    UserFlow ui;
    ui.click("##sidebar_","Bodies");ui.settle();
    std::strcpy(ui.state.body_filter.data(),"EARTH");ui.draw();
    const auto text=ui.text();
    assert(text.find("\nEARTH")!=std::string::npos && text.find("\nMERCURY")==std::string::npos);
    std::strcpy(ui.state.body_filter.data(),"eArTh");ui.draw();
    ui.click("##objects_","EARTH###Earth##earth");ui.settle();
    assert(ui.state.design_view&&ui.state.session.project().bodies[ui.state.selected].id=="earth");
}

static void compact_comparison_controls_remain_accessible() {
    UserFlow ui;ImGui::GetIO().DisplaySize={960,640};
    select_studio_workspace(ui.state,StudioWorkspace::Analyze);ui.state.compare_modes=true;
    ui.draw();ui.draw();
    ui.state.differences.candidates=std::vector<StudioDifferencePixel>{{1,1,1},{2,2,1}};
    ui.state.differences.index=0;
    for(const char* label:{"Left","Right","Next difference","Exit"}) {
        const auto bounds=ui.rect("##scene_",label);
        const auto* inspector=studio_test_window("##inspector_");assert(inspector);
        const auto* sidebar=studio_test_window("##sidebar_");assert(sidebar);
        assert(bounds.Min.x>sidebar->Pos.x+sidebar->Size.x);
        assert(bounds.Max.x<inspector->Pos.x);
    }
    ui.click("##scene_","Exit");assert(!ui.state.differences.is_open());
}

static void loading_mission_keeps_task_controls_visible() {
  for(const auto& task:experiment_missions()) {
    UserFlow ui;
    ui.click("##header_","Experiment");
    assert(ui.state.workspace==StudioWorkspace::Experiment);
    ui.settle();
    ui.click("##inspector_","Experiment tasks");
    auto* window=studio_test_window("##inspector_");
    const auto* tabs=GImGui->TabBars.GetByKey(window->GetID("##inspector-tabs"));assert(tabs);
    const auto example=ImHashStr("Example",0,ImHashStr(task.id.c_str(),0,tabs->Tabs[1].ID));
    const auto bounds=studio_test_item_rect([&]{ui.draw();},window,example);
    ui.click(bounds.GetCenter());
    assert(ui.state.session.project().mission_id==task.id);
    assert(ui.text().find("Coast to task end")!=std::string::npos);
    ui.click("##inspector_","Coast to task end");
    assert(ui.state.session.snapshot().time==task.window_end);
    for(int i=0;i<5000 && (!ui.state.mission_assessment ||
        ui.state.mission_assessment->assessed_time!=task.window_end);++i) {
        ui.draw();std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    assert(ui.state.mission_assessment&&ui.state.mission_assessment->outcome==MissionOutcome::Succeeded);
    const auto saved=ui.state.session.project_for_save();
    const auto dir=std::filesystem::temp_directory_path()/"planet-studio-user-flow";
    std::filesystem::create_directories(dir);
    const auto path=dir/(task.id+".json");
    std::snprintf(ui.state.path.data(),ui.state.path.size(),"%s",path.string().c_str());
    ui.key(ImGuiKey_S,true);assert(ui.state.notice=="Saved"&&!ui.state.history.dirty());
    const auto reopened=open_studio_project(path,false);
    assert(project_document(reopened)==project_document(saved));
    ui.click("##header_","Analyze");assert(!ui.state.session.playing());
    ui.click("##scene_","Compare");assert(ui.state.compare_modes);
    ui.draw();ui.draw();
    const auto canvas=ui.rect("##scene_","##scene-interaction");
    ui.click({canvas.Min.x+canvas.GetWidth()*.75f,canvas.GetCenter().y});
    assert(ui.state.selected_pixel_x>=ui.state.render.width/2);
    ui.key(ImGuiKey_RightArrow);assert(ui.state.inspect_pixel);
    ui.click("##header_","Experiment");assert(!ui.state.compare_modes&&!ui.state.inspect_pixel);
    ui.key(ImGuiKey_O,true);assert(ui.state.notice=="Loaded");
    assert(ui.state.session.snapshot().time==task.window_end);
    assert(ui.state.session.project().experiment->impulses.size()==1);
    std::filesystem::remove(path);
  }
}

static void surface_edit_survives_analysis_and_reopening() {
    UserFlow ui;
    ui.click("##sidebar_","Bodies");ui.settle();
    ui.click("##objects_","EARTH###Earth##earth");ui.settle();
    assert(ui.state.design_view&&ui.state.design_tab_active);
    const auto original=project_document(ui.state.session.project());
    const auto canvas=ui.rect("##scene_","##scene-interaction");
    ui.click(canvas.GetCenter());
    assert(!ui.state.session.project().bodies[3].design.sculpt_visible.empty());
    const auto sculpted=project_document(ui.state.session.project());assert(sculpted!=original);
    ui.key(ImGuiKey_Z,true);assert(project_document(ui.state.session.project())==original);
    ui.key(ImGuiKey_Z,true,true);assert(project_document(ui.state.session.project())==sculpted);
    ui.click("##inspector_","Show baseline");assert(ui.state.compare_baseline);
    ui.click(canvas.GetCenter());assert(project_document(ui.state.session.project())==sculpted);
    ui.click("##inspector_","Show baseline");assert(!ui.state.compare_baseline);
    ui.click("##header_","Analyze");
    ui.click("##scene_","Compare");ui.draw();ui.draw();
    const auto analysis=ui.rect("##scene_","##scene-interaction");
    ui.click(analysis.GetCenter());
    assert(project_document(ui.state.session.project())==sculpted);
    ui.click("##header_","Explore");
    ui.draw();ui.draw();
    assert(!ui.state.inspect_pixel&&ui.state.design_tab_active);
    ui.click("##scene_","Back to system");ui.settle();
    assert(!ui.state.design_view&&!ui.state.camera_transition);
    const auto dir=std::filesystem::temp_directory_path()/"planet-studio-user-flow";
    std::filesystem::create_directories(dir);const auto path=dir/"surface.json";
    std::snprintf(ui.state.path.data(),ui.state.path.size(),"%s",path.string().c_str());
    ui.key(ImGuiKey_S,true);assert(ui.state.notice=="Saved");
    ui.key(ImGuiKey_O,true);assert(ui.state.notice=="Loaded");
    assert(project_document(ui.state.session.project())==sculpted);
    std::filesystem::remove(path);
}

static void featured_earth_reopens_saved_physical_surface() {
    UserFlow ui;
    assert(apply_studio_celestial_preset(ui.state,3));ui.draw();ui.draw();
    ui.click("##sidebar_","Bodies");ui.settle();
    ui.click("##objects_","EARTH###Earth##earth");ui.settle();
    assert(ui.state.design_view && ui.state.selected==1);
    ui.click(ui.rect("##scene_","##scene-interaction").GetCenter());
    assert(!ui.state.session.project().bodies[1].design.sculpt_visible.empty());
    const auto sculpted=project_document(ui.state.session.project());
    const auto dir=std::filesystem::temp_directory_path()/"planet-studio-user-flow";
    std::filesystem::create_directories(dir);const auto path=dir/"physical-surface.json";
    std::snprintf(ui.state.path.data(),ui.state.path.size(),"%s",path.string().c_str());
    ui.click("##sidebar_","Save");assert(ui.state.notice=="Saved");
    ui.click("##scene_","Back to system");ui.settle();
    ui.click("##sidebar_","Featured");ui.draw();ui.draw();
    auto* stories=studio_test_window("##objects_");assert(stories);
    ui.click({stories->WorkRect.Min.x+40,stories->WorkRect.Min.y+40});ui.settle();
    assert(ui.state.design_view && ui.state.session.project().bodies[ui.state.selected].id=="earth");
    assert(ui.state.demos.active()==DemoPreset::None);
    assert(project_document(ui.state.session.project())==sculpted);
    assert(project_document(open_studio_project(path,false))==sculpted);
    ui.click("##scene_","Back to system");ui.settle();
    stories=studio_test_window("##objects_");assert(stories);
    ui.click({stories->WorkRect.Min.x+40,stories->WorkRect.Min.y+40});ui.settle();
    assert(ui.state.design_view && project_document(ui.state.session.project())==sculpted);
    std::filesystem::remove(path);
}

static void opening_physical_scene_scrolls_without_camera_jump() {
    UserFlow ui;
    assert(apply_studio_celestial_preset(ui.state,3));
    const auto project=ui.state.session.project();
    ui.state=StudioState(project,"opening-scroll.json");
    initialize_studio_presentation(ui.state);ui.draw();ui.draw();
    const auto canvas=ui.rect("##scene_","##scene-interaction");
    ImGui::GetIO().AddMousePosEvent(canvas.GetCenter().x,canvas.GetCenter().y);ui.draw();ui.draw();
    const double before=ui.state.render.camera.zoom;
    ImGui::GetIO().AddMouseWheelEvent(0,1);ui.draw();ui.draw();
    assert(std::abs(ui.state.render.camera.zoom/before-.88)<1e-6 &&
        "First scroll must zoom in smoothly from the opening camera");
}

static void mission_overview_restores_system() {
    UserFlow ui;
    const auto system=project_document(ui.state.session.project());
    assert(start_studio_mission(ui.state,"orbit-change",true));
    select_studio_overview(ui.state,StudioOverview::InnerSystem);ui.settle();
    assert(project_document(ui.state.session.project())==system);
    assert(ui.state.overview==StudioOverview::InnerSystem);
    assert(!ui.state.design_view && ui.state.suspended_experiment);
}

static void mission_resume_exits_demo() {
    for(const auto preset:{DemoPreset::EarthTerrain,DemoPreset::Collision}) {
        UserFlow ui;
        assert(start_studio_mission(ui.state,"orbit-change",true));
        ui.state.session.seek(12);
        assert(leave_studio_mission(ui.state));
        activate_studio_preset(ui.state,preset);ui.draw();
        ui.click("##scene_","Resume experiment");ui.draw();
        assert(ui.state.demos.active()==DemoPreset::None && !ui.state.saved_view);
        const auto input=make_studio_render_input(ui.state);
        assert(input.project.mission_id=="orbit-change");
        assert(ui.state.session.snapshot().time==12);
    }
}

static void mission_resume_preserves_framing() {
    for(const char* task:{"orbit-change","jupiter-flyby"}) {
        UserFlow ui;
        assert(start_studio_mission(ui.state,task,true));
        ui.state.session.seek(12);
        focus_studio_selected(ui.state);ui.settle();
        const auto before=make_studio_render_input(ui.state);
        const auto selected=ui.state.selected;
        assert(leave_studio_mission(ui.state));
        assert(resume_studio_mission(ui.state));
        const auto after=make_studio_render_input(ui.state);
        assert(after.project.view_extent==before.project.view_extent);
        assert(after.config.camera.zoom==before.config.camera.zoom);
        assert(after.config.camera.target.x==before.config.camera.target.x);
        assert(after.config.camera.target.y==before.config.camera.target.y);
        assert(ui.state.selected==selected && ui.state.follow_selected);
    }
}

int main() {
    const std::string test=std::getenv("PLANET_USER_FLOW")?std::getenv("PLANET_USER_FLOW"):"all";
    if(test=="all"||test=="catalog")catalog_search_matches_visible_names();
    if(test=="all"||test=="compact")compact_comparison_controls_remain_accessible();
    if(test=="all"||test=="mission")loading_mission_keeps_task_controls_visible();
    if(test=="all"||test=="surface")surface_edit_survives_analysis_and_reopening();
    if(test=="all"||test=="physical-surface")featured_earth_reopens_saved_physical_surface();
    if(test=="all"||test=="opening-scroll")opening_physical_scene_scrolls_without_camera_jump();
    if(test=="all"||test=="mission-overview")mission_overview_restores_system();
    if(test=="all"||test=="mission-demo")mission_resume_exits_demo();
    if(test=="all"||test=="mission-framing")mission_resume_preserves_framing();
    if(test=="all"||test=="mission-return") {
        UserFlow ui;
        auto edited=ui.state.session.project();edited.bodies[3].design.relief=2.1;
        assert(apply_studio_edit(ui.state,edited,"Relief","earth"));
        const auto system=project_document(ui.state.session.project());
        assert(start_studio_mission(ui.state,"orbit-change",true));ui.draw();ui.draw();
        ui.state.session.seek(12);ui.draw();
        ui.click("##scene_","Back to system");ui.settle();
        assert(project_document(ui.state.session.project())==system);
        assert(ui.state.workspace==StudioWorkspace::Explore && !ui.state.design_view);
        ui.click("##scene_","Resume experiment");ui.settle();
        assert(ui.state.session.project().mission_id=="orbit-change");
        assert(ui.state.session.snapshot().time==12 && ui.state.session.project().experiment->impulses.size()==1);
    }
    std::cout<<"User workflows passed\n";
}
