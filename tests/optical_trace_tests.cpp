// Exercise the actual shader as well as the public trace produced by rasterization.
#include "../src/raster_renderer.cpp"
#include "pixel_trace_checks.h"
#include <cassert>
#include <iostream>

using namespace planet_sandbox;

static Texture white_texture() {
    Texture t;t.width=t.height=2;t.rgba.assign(16,255);build_texture_mips(t,false);return t;
}

static void test_recorded_light_and_shadow_bypass() {
    Appearance appearance;DesignOverrides design;design.cloud_opacity=1;design.cloud_shadow=1;
    const auto texture=white_texture();
    OpticalBody sun{"named-star",{0,0,3},.1};
    std::vector<OpticalBody> bodies{sun,{"blocker",{0,0,2},.4}};
    Material m{appearance,{1,1,1},{1,1,1},false};
    m.id="receiver";m.design=&design;m.kind=BodyKind::Earth;m.color_map=&texture;
    m.cloud_map=&texture;m.sun=&sun;m.optical_bodies=&bodies;m.photographic=true;m.light={0,0,1};
    const auto eclipsed=shade_fragment(m,.2,.5,{0,0,1},{0,0,1},{0,0,1},false,{},true);
    assert(eclipsed.illumination);
    const auto& recorded=*eclipsed.illumination;
    assert(recorded.light_source_id=="named-star");
    assert(recorded.world_position.z==1 && recorded.light_direction.z==1);
    assert(recorded.irradiance==.25 && recorded.body_eclipse_visibility==0);
    assert(recorded.cloud_transmission<1 && !recorded.occluders.empty());
    assert(recorded.cloud_transmission_used && !recorded.ring_transmission_used && !recorded.self_shadow_used);
    m.shadows=false;
    const auto bypass=shade_fragment(m,.2,.5,{0,0,1},{0,0,1},{0,0,1},false,{},true);
    assert(bypass.illumination->body_eclipse_visibility==1);
    assert(bypass.illumination->cloud_transmission==1 && bypass.illumination->ring_transmission==1);
    assert(bypass.illumination->self_shadow_visibility==1 && bypass.illumination->occluders.empty());
    assert(bypass.color.r>eclipsed.color.r);
    m.shadows=true;m.optical_bodies=nullptr;m.cloud_map=nullptr;
    const auto absent=shade_fragment(m,.2,.5,{0,0,1},{0,0,1},{0,0,1},false);
    assert(bypass.color.r==absent.color.r && bypass.color.g==absent.color.g && bypass.color.b==absent.color.b);
    m.emissive=true;
    const auto emitted=shade_fragment(m,.2,.5,{0,0,1},{0,0,1},{0,0,1},false,{},true);
    assert(!emitted.illumination); // Emission does not consume eclipse or distance attenuation.
}

static void test_recorded_ring_factors() {
    Appearance appearance;DesignOverrides design;const auto texture=white_texture();
    Material m{appearance,{1,1,1},{1,1,1},false};
    m.design=&design;m.kind=BodyKind::Saturn;m.color_map=&texture;m.ring_map=&texture;
    m.ring_normal={0,1,0};m.light={0,.8,.6};
    const Vec3 world{0,-.5,std::sqrt(.75)};
    const auto shadow=shade_fragment(m,.3,.5,world,world,{0,0,1},false,{},true);
    assert(shadow.illumination->ring_transmission<1 && shadow.illumination->ring_transmission>=0);
    assert(shadow.illumination->ring_transmission_used);
    m.shadows=false;
    const auto bypass=shade_fragment(m,.3,.5,world,world,{0,0,1},false,{},true);
    assert(bypass.illumination->ring_transmission==1 && bypass.color.r>shadow.color.r);
    m.shadows=true;m.light={0,0,1};
    const auto ring=shade_fragment(m,.3,.5,{0,1,0},{0,0,-1.5},{0,0,1},true,{},true);
    assert(ring.illumination->self_shadow_visibility==0);
    assert(ring.illumination->self_shadow_used && !ring.illumination->cloud_transmission_used);
    m.shadows=false;
    const auto ring_bypass=shade_fragment(m,.3,.5,{0,1,0},{0,0,-1.5},{0,0,1},true,{},true);
    assert(ring_bypass.illumination->self_shadow_visibility==1);
}

static void test_trace_replay_and_parallel_equality() {
    Project p;p.view_extent=1;p.display_scale=1;p.solar_system=true;p.flexible_catalog=true;
    p.bodies={{"renamed-star","Star",1,.1,{-3,1,2},{}},{"earth","Earth",1,.5,{0,0,0},{}}};
    p.bodies[0].kind=BodyKind::Sun;p.bodies[1].kind=BodyKind::Earth;
    p.bodies[1].display_radius=.5;
    SceneSnapshot scene;scene.bodies={{"renamed-star",{-3,1,2},{},1,.1},{"earth",{0,0,0},{},1,.5}};
    RenderConfig c;c.width=48;c.height=40;c.workers=1;c.trace_x=24;c.trace_y=20;
    c.eclipses=true;c.sampling=SamplingMode::MSAA4;
    c.preview_light=true; // A catalog star keeps its actual direction even when preview controls are enabled.
    const auto serial=render_scene(p,scene,c);assert(serial.trace);check_pixel_process(*serial.trace);
    c.workers=4;const auto parallel=render_scene(p,scene,c);assert(parallel.trace);
    assert(serial.image.rgb==parallel.image.rgb && serial.trace->resolved_linear_rgb==parallel.trace->resolved_linear_rgb);
    assert(serial.trace->events.size()==parallel.trace->events.size());
    bool surface=false,cloud=false,atmosphere=false,shared=false;
    for(std::size_t e=0;e<serial.trace->events.size();++e) {
        const auto& a=serial.trace->events[e];const auto& b=parallel.trace->events[e];
        assert(a.shading.size()==b.shading.size());
        for(std::size_t s=0;s<a.shading.size();++s) {
            const auto& x=a.shading[s];const auto& y=b.shading[s];
            assert(x.linear_rgb==y.linear_rgb && x.alpha==y.alpha && x.illumination.size()==y.illumination.size());
            if(a.surface==TraceSurface::Body)surface=true;
            if(a.surface==TraceSurface::Cloud)cloud=true;
            if(a.surface==TraceSurface::Atmosphere)atmosphere=true;
            assert(x.illumination.size()==(a.surface==TraceSurface::Atmosphere?4:1));
            for(std::size_t k=0;k<x.illumination.size();++k) {
                const auto& i=x.illumination[k];const auto& j=y.illumination[k];
                assert(i.light_source_id=="renamed-star" && i.light_source_id==j.light_source_id);
                assert(std::abs(i.light_direction.x+3/std::sqrt(14.0))<1e-12);
                assert(i.world_position.x==j.world_position.x && i.world_position.y==j.world_position.y && i.world_position.z==j.world_position.z);
                assert(i.light_direction.x==j.light_direction.x && i.light_direction.y==j.light_direction.y && i.light_direction.z==j.light_direction.z);
                assert(i.irradiance==j.irradiance && i.cloud_transmission==j.cloud_transmission && i.ring_transmission==j.ring_transmission);
                assert(i.body_eclipse_visibility==j.body_eclipse_visibility && i.self_shadow_visibility==j.self_shadow_visibility && i.density_weight==j.density_weight && i.occluders==j.occluders);
                assert(i.cloud_transmission_used==j.cloud_transmission_used && i.ring_transmission_used==j.ring_transmission_used && i.self_shadow_used==j.self_shadow_used);
                if(a.surface==TraceSurface::Atmosphere)
                    assert(!i.cloud_transmission_used && !i.ring_transmission_used && !i.self_shadow_used);
            }
            int recipients=0;for(const auto& step:a.samples)if(step.shading_index==int(s) && step.action==TraceAction::Written)++recipients;
            shared|=recipients>1;
        }
    }
    if(!(surface && cloud && atmosphere && shared))std::cerr<<"coverage surface="<<surface<<" cloud="<<cloud<<" atmosphere="<<atmosphere<<" shared="<<shared<<'\n';
    assert(surface && cloud && atmosphere && shared);
    c.high_frequency=false;const auto lowpass=render_scene(p,scene,c);
    assert(lowpass.image.rgb!=parallel.image.rgb);
    c.shadows=false;const auto unshadowed=render_scene(p,scene,c);
    for(const auto& e:unshadowed.trace->events)for(const auto& s:e.shading)for(const auto& i:s.illumination)
        assert(i.cloud_transmission==1 && i.ring_transmission==1 && i.body_eclipse_visibility==1 && i.self_shadow_visibility==1);
}

int main() {
    test_recorded_light_and_shadow_bypass();test_recorded_ring_factors();test_trace_replay_and_parallel_equality();
    std::cout<<"Recorded optical factors, shadow bypass, trace replay and parallel equality passed\n";
}
