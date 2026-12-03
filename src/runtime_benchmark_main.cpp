#include "planet_sandbox/aa_benchmark.h"
#include "planet_sandbox/demo_presets.h"
#include "planet_sandbox/solar_system.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif
#ifndef _WIN32
#include <sys/resource.h>
#endif
using namespace planet_sandbox;
int main(int argc,char** argv) {
    try {
        std::filesystem::path output;
        int width=320,height=240,frames=11,workers=1;
        for(int i=1;i<argc;++i) {
            const std::string arg=argv[i];
            if(arg=="--help") {
                std::cout<<"planet_runtime_benchmark --output-dir NEW_DIR [--width 320 --height 240 --frames 11 --workers 1]\n";
                return 0;
            }
            if(i+1>=argc)throw std::invalid_argument("Missing option value");
            const std::string value=argv[++i];
            if(arg=="--output-dir")output=std::filesystem::u8path(value);
            else if(arg=="--width")width=std::stoi(value);
            else if(arg=="--height")height=std::stoi(value);
            else if(arg=="--frames")frames=std::stoi(value);
            else if(arg=="--workers")workers=std::stoi(value);
            else throw std::invalid_argument("Unknown option: "+arg);
        }
        if(output.empty()||width<16||height<16||width>1920||height>1080||frames<3||frames>1000||workers<0||workers>32)
            throw std::invalid_argument("Output required; dimensions 16..1920 / 16..1080; frames 3..1000");
        if(!std::filesystem::create_directory(output))throw std::invalid_argument("Output directory already exists");
        const auto source=make_solar_system_project();
        std::ofstream project(output/"project.json");write_project(project,source);
        std::ofstream metrics(output/"metrics.csv");
        metrics<<"scene,frames,width,height,median_ms,p95_ms,mean_frame_delta,shades,peak_rss_kib,workers\n";
        for(const std::string name:{"overview","earth","saturn","jupiter","collision","pixel"}) {
            auto fixture=make_aa_benchmark_scene(source,name=="saturn"?AAScene::Saturn:AAScene::Earth,width,height);
            auto& c=fixture.config;c.sampling=SamplingMode::MSAA4;c.workers=workers;
            Simulation moving(source);
            DemoPresets demos;
            if(name=="overview") {fixture.project=source;fixture.snapshot=moving.snapshot();c.camera.zoom=.55;}
            if(name=="jupiter") {
                const auto& b=source.bodies[5];fixture.snapshot.bodies={{b.id,{0,0},{},b.mass,b.radius}};
                fixture.project.view_extent=b.display_radius*.95;
            }
            if(name=="collision") {demos.activate(DemoPreset::Collision,source);fixture.project=demos.project(source);c.camera.target={4.6,0};}
            if(name=="pixel") {c.trace_x=width/2;c.trace_y=height/2;}
            render_scene(fixture.project,fixture.snapshot,c); // warm-up outside timing
            std::vector<double> times;
            Image previous;
            double difference=0;std::uint64_t shades=0;
            for(int f=0;f<frames;++f) {
                c.camera.yaw+=.002;c.camera.zoom*=1.0001;
                if(name=="overview") {moving.advance_to((f+1)*.025);fixture.snapshot=moving.snapshot();}
                if(name=="collision") {demos.step(.025);fixture.snapshot=demos.snapshot({});}
                const auto result=render_scene(fixture.project,fixture.snapshot,c);
                times.push_back(result.render_ms);shades=result.shade_evaluations;
                if(!previous.rgb.empty())for(std::size_t i=0;i<previous.rgb.size();++i)
                    difference+=std::abs(int(previous.rgb[i])-int(result.image.rgb[i]));
                if(f==0)write_png((output/(name+".png")).string(),result.image);
                previous=result.image;
            }
            std::sort(times.begin(),times.end());
            long long rss=0;
#ifdef _WIN32
            PROCESS_MEMORY_COUNTERS memory{};
            if(GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory)))rss=memory.PeakWorkingSetSize/1024;
#endif
#ifndef _WIN32
            rusage usage{};getrusage(RUSAGE_SELF,&usage);rss=usage.ru_maxrss;
#ifdef __APPLE__
            rss/=1024;
#endif
#endif
            metrics<<name<<','<<frames<<','<<width<<','<<height<<','<<times[times.size()/2]<<','
                <<times[std::size_t(std::ceil(times.size()*.95))-1]<<','
                <<difference/((frames-1)*double(width)*height*3)<<','<<shades<<','<<rss<<','<<workers<<'\n';
        }
        if(!metrics)throw std::runtime_error("Metrics write failed");
        std::cout<<"Runtime fixtures and metrics written to "<<output<<'\n';
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
