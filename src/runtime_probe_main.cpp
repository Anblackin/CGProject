#include "planet_sandbox/studio_render_pipeline.h"
#include "planet_sandbox/solar_system.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
using namespace planet_sandbox;
int main(int argc,char** argv) {
    try {
        int workers=0;double seconds=2;
        for(int i=1;i<argc;++i) {
            const std::string arg=argv[i];
            if(arg=="--help"){std::cout<<"planet_runtime_probe [--workers 0..32 --seconds 0.2..10]\n";return 0;}
            if(i+1>=argc)throw std::invalid_argument("Missing value");
            if(arg=="--workers")workers=std::stoi(argv[++i]);
            else if(arg=="--seconds")seconds=std::stod(argv[++i]);
            else throw std::invalid_argument("Unknown option");
        }
        if(workers<0||workers>32||!std::isfinite(seconds)||seconds<.2||seconds>10)throw std::invalid_argument("Invalid probe limits");
        StudioState state(make_solar_system_project(),"runtime-probe.json");
        activate_studio_preset(state,DemoPreset::EarthTerrain);
        while(state.camera_transition)advance_studio(state,.1);
        state.render.width=640;state.render.height=480;state.render.workers=workers;
        state.render.sampling=SamplingMode::MSAA4;state.preview_interacting=true;
        StudioRenderPipeline pipeline;
        const auto warm=make_studio_render_input(state);
        render_scene(warm.project,warm.snapshot,warm.config);
        const auto start=std::chrono::steady_clock::now();
        const auto elapsed=[&]{return std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();};
        std::uint64_t observed=0;std::vector<double> ages,costs;double last_move=-1;int width=0;
        while(elapsed()<seconds) {
            const double now=elapsed();
            if(now-last_move>.035){state.render.camera.yaw+=.004;last_move=now;}
            pipeline.update(state,make_studio_render_input(state),now);
            if(state.frame_cache.displayed_input && observed!=state.frame_cache.render_count) {
                observed=state.frame_cache.render_count;ages.push_back(state.frame_cache.request_to_display_ms);
                costs.push_back(state.frame_cache.frame->render_ms);width=state.frame_cache.frame->image.width;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        state.preview_interacting=false;const double release=elapsed();
        for(;;) {
            pipeline.update(state,make_studio_render_input(state),elapsed());
            if(!state.frame_cache.preview && studio_frame_can_interact(state))break;
            if(elapsed()>seconds+10)throw std::runtime_error("Full-quality refinement timed out");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if(ages.empty())throw std::runtime_error("No preview frames completed");
        const double refine=(elapsed()-release)*1000;
        std::sort(ages.begin(),ages.end());std::sort(costs.begin(),costs.end());
        std::cout<<"workers,frames,median_request_ms,p95_request_ms,median_render_ms,last_preview_width,refine_ms\n"
            <<workers<<','<<ages.size()<<','<<ages[ages.size()/2]<<','<<ages[std::size_t(std::ceil(ages.size()*.95))-1]
            <<','<<costs[costs.size()/2]<<','<<width<<','<<refine<<'\n';
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
