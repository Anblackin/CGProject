#include "planet_sandbox/aa_benchmark.h"
#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/solar_system.h"
#include <GLFW/glfw3.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
using namespace planet_sandbox;
int main(int argc,char** argv) {
    if(argc<2||argc>3){std::cerr<<"Usage: planet_studio_visual_smoke OUTPUT.png [eclipse|jupiter|moon|mission]\n";return 1;}
    if(!glfwInit()){std::cerr<<"GLFW initialization failed\n";return 1;}
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,0);
    auto* window=glfwCreateWindow(1280,800,"Studio visual smoke",nullptr,nullptr);assert(window);
    glfwMakeContextCurrent(window);
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1280,800};io.DeltaTime=1.f/60;
    ImGui::StyleColorsDark();ImGui_ImplOpenGL3_Init("#version 130");
    StudioState s(make_solar_system_project(),"visual-smoke.json");s.selected=3;
    s.session.begin_simulation();s.session.set_playing(false);s.velocity_tool=true;
    s.render.width=640;s.render.height=480;s.render.sampling=SamplingMode::MSAA4;
    s.render.camera.target=s.session.snapshot().bodies[3].position;s.render.camera.zoom=.15;
    s.pending_delta={.05,.09};
    if(argc==3) {
        s.session.return_to_design();const std::string preset=argv[2];
        if(preset=="mission") {
            assert(start_studio_mission(s,"orbit-change",true));s.session.seek(60);
            for(int i=0;i<2000&&!s.mission_assessment;++i){update_studio_experiment_assessment(s);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
            assert(s.mission_assessment);s.selected=int(s.session.project().bodies.size()-1);
        }else {
            assert(apply_studio_celestial_preset(s,preset=="jupiter"?2:preset=="moon"?1:3));
            s.session.begin_simulation();s.session.set_playing(false);s.follow_selected=true;
        }
        s.pending_delta={};s.velocity_tool=false;
    }
    for(int i=0;i<1000&&!s.prediction;++i){update_studio_prediction(s);std::this_thread::sleep_for(std::chrono::milliseconds(2));}
    assert(s.prediction);
    GLuint texture=0;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    auto input=make_studio_render_input(s);auto frame=render_studio_frame(s,input);
    s.frame_cache.displayed_input=input;s.frame_cache.frame=frame;
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,frame.image.width,frame.image.height,0,GL_RGB,GL_UNSIGNED_BYTE,frame.image.rgb.data());
    const auto draw=[&] {
        ImGui_ImplOpenGL3_NewFrame();ImGui::NewFrame();draw_studio(s,ImTextureID(texture),input,frame,false);ImGui::Render();
        glViewport(0,0,1280,800);glClearColor(.04f,.05f,.07f,1);glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());glFinish();
    };
    draw();draw();
    ImGuiWindow* inspector=nullptr;
    for(auto* item:GImGui->Windows)if(std::string(item->Name).find("/##inspector_")!=std::string::npos)inspector=item;
    assert(inspector);
    const auto* tabs=GImGui->TabBars.GetByKey(inspector->GetID("##inspector-tabs"));assert(tabs&&tabs->Tabs.Size==3);
    const auto tab=tabs->Tabs[1];
    io.AddMousePosEvent(tabs->BarRect.Min.x+tab.Offset+tab.Width/2,tabs->BarRect.GetCenter().y);draw();
    io.AddMouseButtonEvent(0,true);draw();io.AddMouseButtonEvent(0,false);draw();draw();
    Image image{1280,800,std::vector<std::uint8_t>(1280*800*3)};
    glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,1280,800,GL_RGB,GL_UNSIGNED_BYTE,image.rgb.data());
    for(int y=0;y<400;++y)for(int x=0;x<1280*3;++x)std::swap(image.rgb[y*1280*3+x],image.rgb[(799-y)*1280*3+x]);
    write_png(argv[1],image);
    assert(glGetError()==GL_NO_ERROR);
    ImGui_ImplOpenGL3_Shutdown();glDeleteTextures(1,&texture);ImGui::DestroyContext();glfwDestroyWindow(window);glfwTerminate();
    std::cout<<"OpenGL frame and Experiment tab rendered to "<<argv[1]<<'\n';
}
