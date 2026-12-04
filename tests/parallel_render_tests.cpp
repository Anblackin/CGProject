#include "planet_sandbox/aa_benchmark.h"
#include "planet_sandbox/solar_system.h"
#include "pixel_trace_checks.h"
#include <cassert>
#include <iostream>
using namespace planet_sandbox;
int main() {
    for(auto scene:{AAScene::Earth,AAScene::Saturn,AAScene::Orbit})
    for(auto mode:{SamplingMode::Single,SamplingMode::SSAA4,SamplingMode::MSAA4,SamplingMode::SSAA16}) {
        auto f=make_aa_benchmark_scene(make_solar_system_project(),scene,97,71);
        f.config.sampling=mode;f.config.workers=1;
        f.config.trace_x=48;f.config.trace_y=35;
        const auto a=render_scene(f.project,f.snapshot,f.config);
        f.config.workers=4;
        const auto b=render_scene(f.project,f.snapshot,f.config);
        assert(a.image.rgb==b.image.rgb);
        assert(a.body_index==b.body_index);
        assert(a.surface_cloud==b.surface_cloud);
        assert(a.sample_surface_variation==b.sample_surface_variation);
        assert(a.shade_evaluations==b.shade_evaluations);
        for(std::size_t i=0;i<a.surface_uv.size();++i)
            assert(a.surface_uv[i].x==b.surface_uv[i].x && a.surface_uv[i].y==b.surface_uv[i].y);
        assert(a.trace && b.trace);
        check_pixel_process(*a.trace);check_pixel_process(*b.trace);
        assert(a.trace->events.size()==b.trace->events.size());
        assert(a.trace->resolved_linear_rgb==b.trace->resolved_linear_rgb);
        for(std::size_t i=0;i<a.trace->events.size();++i) {
            const auto& x=a.trace->events[i];const auto& y=b.trace->events[i];
            assert(x.primitive_id==y.primitive_id && x.primitive==y.primitive && x.clipped_part==y.clipped_part);
            assert(x.shading.size()==y.shading.size());
            for(std::size_t j=0;j<x.samples.size();++j) {
                assert(x.samples[j].action==y.samples[j].action);
                assert(x.samples[j].after.linear_rgb==y.samples[j].after.linear_rgb);
                assert(x.samples[j].after.depth==y.samples[j].after.depth);
            }
        }
    }
    std::cout<<"Parallel render equivalence passed\n";
}
