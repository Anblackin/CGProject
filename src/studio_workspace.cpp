#include "planet_sandbox/studio_ui.h"

#include <algorithm>
#include <cmath>

namespace planet_sandbox {
namespace {
float bounded_dimension(float value) {
    return std::isfinite(value) ? std::max(0.f, value) : 0.f;
}

bool analysis_requested(const StudioState& state) {
    return state.compare_modes || state.inspect_pixel || state.pixel_tab_active ||
           state.select_pixel_tab;
}
} // namespace

StudioLayout studio_layout(float width, float height, bool navigation_open, bool inspector_open) {
    width = bounded_dimension(width);
    height = bounded_dimension(height);
    constexpr float gap = 8.f;
    StudioLayout layout;
    layout.compact_navigation = !navigation_open || width < 1160.f;
    const float navigation_width = layout.compact_navigation ? (width <= 320.f ? 48.f : 64.f) : 280.f;
    layout.navigation_width = std::min(navigation_width, std::max(0.f, width - gap));
    float remaining = width - layout.navigation_width;
    if (layout.navigation_width > 0.f) remaining = std::max(0.f, remaining - gap);
    if (inspector_open) {
        const float preferred = width >= 1160.f ? 340.f : 320.f;
        // The canvas keeps its minimum whenever the window can accommodate it.
        // Below that size, panels give their remaining space back to the scene.
        layout.inspector_width = std::min(preferred,
            std::max(0.f, remaining - gap - std::min(240.f, remaining)));
        if (layout.inspector_width > 0.f) remaining -= layout.inspector_width + gap;
    }
    layout.scene_width = std::max(0.f, remaining);
    const float below_header = std::max(0.f, height - 80.f);
    layout.timeline_height = std::min(height >= 700.f ? 140.f : 132.f, below_header);
    layout.body_height = std::max(0.f,below_header - layout.timeline_height-36.f);
    return layout;
}

StudioWorkspace effective_studio_workspace(const StudioState& state) {
    return analysis_requested(state) ? StudioWorkspace::Analyze : state.workspace;
}

bool studio_inspector_visible(const StudioState& state) {
    return state.inspector_open || state.design_view ||
           state.workspace == StudioWorkspace::Experiment ||
           state.workspace == StudioWorkspace::Analyze || analysis_requested(state);
}

void initialize_studio_presentation(StudioState& state) {
    if(state.session.mode()!=SessionMode::Design || !state.session.project().solar_system ||
       !state.session.project().mission_id.empty() || state.design_view || state.camera_transition)return;
    state.render.celestial_sky=true;
    state.render.camera.pitch=-.82;
    state.render.camera.roll=-.08;
    state.render.camera.target={-state.session.project().view_extent*.20,0,0};
    const auto& project=state.session.project();
    if(project.units==SimulationUnits::Astronomical && project.duration_days<=0) {
        // Opening an orbital overview needs visible discs; physical radii remain
        // in the model and can be enabled explicitly for local observations.
        state.render.true_scale=false;
        double extent=0;
        for(const auto& body:project.bodies)
            extent=std::max(extent,std::hypot(body.position.x,body.position.y,body.position.z)+
                visible_body_radius(project,body,body.radius,false));
        state.render.camera.zoom=std::min(.55,std::max(1e-9,extent/project.view_extent*.70));
        state.render.camera.target={-extent*.20,0,0};
    }
}

void resize_studio_viewport(StudioState& state,float width,float height) {
    if(analysis_requested(state) || state.workspace==StudioWorkspace::Analyze ||
       !std::isfinite(width) || !std::isfinite(height) || width<=0 || height<=0)return;
    const double scale=std::min({1.0,960.0/width,720.0/height});
    const int target_width=std::max(1,int(std::lround(width*scale)));
    const int target_height=std::max(1,int(std::lround(height*scale)));
    if(state.render.width==target_width && state.render.height==target_height)return;
    finish_studio_velocity_drag(state,false);
    state.sculpt_stroke.end();
    state.render.width=target_width;state.render.height=target_height;
}

void select_studio_workspace(StudioState& state, StudioWorkspace workspace) {
    if (workspace != StudioWorkspace::Analyze && effective_studio_workspace(state) == workspace) return;
    state.workspace = workspace;
    state.sculpt_stroke.end();
    if (workspace == StudioWorkspace::Analyze) {
        if(state.camera_transition)state.camera_transition->resume_playback=false;
        state.inspector_open = true;
        state.inspector_tab_request = 2;
        state.inspect_pixel = true;
        state.select_pixel_tab = true;
        if (state.session.mode() == SessionMode::Simulate) state.session.set_playing(false);
        if (state.demos.active() == DemoPreset::Collision) state.demos.set_playing(false);
        if (state.collision_replay) state.collision_replay->playing = false;
        finish_studio_velocity_drag(state, false);
        state.pending_delta = {};
        return;
    }
    state.compare_modes = state.inspect_pixel = state.pixel_tab_active = state.select_pixel_tab = false;
    state.differences = {};
    state.inspector_open = workspace == StudioWorkspace::Experiment || state.design_view;
    state.inspector_tab_request = workspace == StudioWorkspace::Experiment ? 1 : 0;
}
} // namespace planet_sandbox
