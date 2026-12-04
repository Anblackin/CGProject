#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/solar_system.h"
#include "planet_sandbox/studio_render_pipeline.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <sstream>
#include <thread>
using namespace planet_sandbox;
int main() {
    {
        StudioState flight(make_physical_solar_system_project(true),"physical-flight.json");
        begin_studio_design_focus(flight,3);
        const double world_distance=flight.session.project().view_extent*flight.camera_transition->to.zoom;
        while(flight.camera_transition)advance_studio(flight,.1);
        const auto close=make_studio_render_input(flight);
        assert(std::abs(world_distance/(close.project.view_extent*close.config.camera.zoom)-1)<1e-10);
        return_studio_overview(flight);
        assert(std::abs(flight.session.project().view_extent*flight.camera_transition->from.zoom/world_distance-1)<1e-10);
    }
    StudioState s(make_solar_system_project(),"celestial-test.json");
    assert(apply_studio_celestial_preset(s,3));
    assert(s.session.project().bodies.size()==3);
    auto input=make_studio_render_input(s);
    assert(input.project.view_extent<.001 && input.config.near_clip<.00001);
    const auto eclipse=render_scene(input.project,input.snapshot,input.config);
    auto clear=input;clear.config.eclipses=false;
    const auto daylight=render_scene(clear.project,clear.snapshot,clear.config);
    assert(eclipse.image.rgb!=daylight.image.rgb);
    s.inspect_pixel=true;
    const auto analysis=make_studio_render_input(s);assert(!analysis.config.temporal_view && analysis.config.bloom==0);
    s.inspect_pixel=false;
    assert(apply_studio_celestial_preset(s,2));assert(s.session.project().bodies.size()==6);
    auto jupiter=make_studio_render_input(s);assert(jupiter.project.view_extent<.01);
    s.session.begin_simulation();s.session.set_playing(false);s.selected=1;
    s.session.apply_impulse("jupiter",{0,0,.00001});s.session.seek(.1);
    auto snap=s.session.snapshot();assert(snap.bodies[1].position.z!=0);
    focus_studio_selected(s);assert(s.follow_selected && s.local_extent>0);
    s.session.set_playing(true);advance_studio(s,.001);s.session.set_playing(false);
    const auto followed=s.session.snapshot().bodies[1].position;
    assert(std::hypot(s.render.camera.target.x-followed.x,s.render.camera.target.y-followed.y,
                      s.render.camera.target.z-followed.z)<1e-15);
    std::ostringstream saved;write_project(saved,s.session.project_for_save());std::istringstream in(saved.str());
    StudioState restored(read_project(in),"restored-celestial.json");
    assert(restored.session.project().units==SimulationUnits::Astronomical && restored.render.true_scale && restored.render.eclipses);
    const auto old=s.session.snapshot().bodies[1].position;
    assert(std::abs(restored.session.snapshot().bodies[1].position.z-old.z)<1e-12);
    restored.render.width=160;restored.render.height=120;
    focus_studio_selected(restored);auto input3=make_studio_render_input(restored);
    auto frame3=render_scene(input3.project,input3.snapshot,input3.config);
    const auto projected=studio_orbit_project(input3,frame3,restored.session.snapshot().bodies[1].position);
    assert(projected && std::abs(projected->x-80)<1e-6 && std::abs(projected->y-60)<1e-6);
    DemoPresets legacy_demo;bool rejected=false;
    try{legacy_demo.activate(DemoPreset::Collision,restored.session.project());}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected && !legacy_demo.playing());
    Project one;one.bodies={{"probe","Probe",1,.01,{0,0,0},{0,0,1}}};
    StudioState drag(one,"line-of-sight.json");drag.session.begin_simulation();drag.session.set_playing(false);drag.velocity_tool=true;
    auto dinput=make_studio_render_input(drag);auto dframe=render_scene(dinput.project,dinput.snapshot,dinput.config);
    const auto handle=studio_velocity_handle(drag,dinput,dframe);assert(handle);
    assert(begin_studio_velocity_drag(drag,dinput,dframe,handle->tip));
    assert(move_studio_velocity_drag(drag,dinput,dframe,handle->tip));
    assert(std::abs(drag.pending_delta.z)<1e-10);
    StudioState undo(make_solar_system_project(),"undo-celestial.json");
    assert(apply_studio_celestial_preset(undo,3));undo.history.finish();assert(undo_studio_edit(undo));
    assert(undo.session.project().units==SimulationUnits::Teaching && undo.local_extent==0 && !undo.render.true_scale);
    assert(make_studio_render_input(undo).project.view_extent==undo.session.project().view_extent);
    assert(redo_studio_edit(undo));assert(undo.session.project().units==SimulationUnits::Astronomical && undo.render.true_scale);
    StudioState guard(one,"stale-z.json");guard.render.width=80;guard.render.height=60;
    StudioRenderPipeline pipeline;
    for(int i=0;i<1000 && !guard.frame_cache.displayed_input;++i) {
        pipeline.update(guard,make_studio_render_input(guard),i*.01);std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    assert(guard.frame_cache.displayed_input && studio_frame_can_interact(guard));
    guard.render.camera.roll=.1;assert(!studio_frame_can_interact(guard));guard.render.camera.roll=0;
    guard.render.camera.target.z=.1;assert(!studio_frame_can_interact(guard));guard.render.camera.target.z=0;
    auto changed=guard.session.project();changed.bodies[0].position.z=.01;
    guard.session.replace_project(changed);assert(!studio_frame_can_interact(guard));
    std::cout<<"Celestial scene presets, eclipse image and 3D follow passed\n";
}
