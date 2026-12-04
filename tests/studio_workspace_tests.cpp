#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/solar_system.h"

#include <cassert>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <filesystem>
#include <fstream>

using namespace planet_sandbox;

namespace {
Project workspace_project() {
    Project project;
    project.bodies = {{"a", "A", 1, .1, {-2, 0}, {0, -.1}},
                      {"b", "B", 1, .1, {2, 0}, {0, .1}}};
    return project;
}

void assert_layout_fits(float width, float height, bool navigation, bool inspector) {
    const auto layout = studio_layout(width, height, navigation, inspector);
    for (float value : {layout.navigation_width, layout.inspector_width,
                        layout.scene_width, layout.body_height, layout.timeline_height}) {
        assert(std::isfinite(value) && value >= 0);
    }
    const float gaps = (layout.navigation_width > 0 ? 8.f : 0.f) +
                       (layout.inspector_width > 0 ? 8.f : 0.f);
    assert(layout.navigation_width + layout.scene_width + layout.inspector_width + gaps <= width + .01f);
    assert(layout.body_height + layout.timeline_height <= height + .01f);
    if (!inspector) assert(layout.inspector_width == 0);
}

// Catches a fixed wide sidebar or inspector consuming the scene on small windows.
void layout_adapts_without_panel_overflow() {
    for (float width : {0.f, 1.f, 8.f, 48.f, 320.f, 600.f, 700.f, 960.f, 1160.f, 1440.f, 2560.f}) {
        for (float height : {0.f, 1.f, 64.f, 120.f, 480.f, 699.f, 700.f, 900.f, 1440.f}) {
            for (bool navigation : {false, true}) {
                for (bool inspector : {false, true}) assert_layout_fits(width, height, navigation, inspector);
            }
        }
    }
    const auto explore = studio_layout(1440, 900, true, false);
    assert(explore.scene_width >= 1440 * .65f);
    assert(!explore.compact_navigation);
    const auto compact = studio_layout(960, 600, true, true);
    assert(compact.compact_navigation && compact.navigation_width <= 64);
    assert(compact.scene_width >= 400 && compact.inspector_width >= 280);
    const auto narrow = studio_layout(600, 480, true, true);
    assert(narrow.compact_navigation && narrow.scene_width >= 240);
    assert(narrow.inspector_width >= 280);
    const auto collapsed = studio_layout(1440, 900, false, true);
    assert(collapsed.compact_navigation && collapsed.navigation_width <= 64);
    assert(collapsed.scene_width > studio_layout(1440, 900, true, true).scene_width);
    const auto tall = studio_layout(1440, 900, true, false);
    const auto short_window = studio_layout(1440, 600, true, false);
    assert(tall.timeline_height > short_window.timeline_height);
    assert(tall.body_height + tall.timeline_height == 784);
    assert(short_window.body_height + short_window.timeline_height == 484);
}

void layout_sanitizes_invalid_dimensions() {
    for (float invalid : {-1.f, -100.f, std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
        const auto layout = studio_layout(invalid, invalid, true, true);
        assert(layout.navigation_width == 0 && layout.inspector_width == 0 && layout.scene_width == 0);
        assert(layout.body_height == 0 && layout.timeline_height == 0);
    }
    const auto maximum = studio_layout(std::numeric_limits<float>::max(),
                                       std::numeric_limits<float>::max(), true, true);
    assert(std::isfinite(maximum.scene_width) && std::isfinite(maximum.body_height));
}

// Catches inspectors disappearing when analysis was opened outside navigation.
void analysis_flags_determine_workspace_and_inspector_visibility() {
    StudioState state(workspace_project(), "workspace.json");
    assert(effective_studio_workspace(state) == StudioWorkspace::Explore);
    assert(!studio_inspector_visible(state));
    for (bool StudioState::*flag : {&StudioState::compare_modes, &StudioState::inspect_pixel,
                                    &StudioState::pixel_tab_active, &StudioState::select_pixel_tab}) {
        state.*flag = true;
        assert(effective_studio_workspace(state) == StudioWorkspace::Analyze);
        assert(studio_inspector_visible(state));
        state.*flag = false;
    }
    state.workspace = StudioWorkspace::Experiment;
    assert(studio_inspector_visible(state));
    assert(effective_studio_workspace(state) == StudioWorkspace::Experiment);
    state.workspace = StudioWorkspace::Analyze;
    assert(studio_inspector_visible(state));
    state.workspace = StudioWorkspace::Explore;
    state.design_view = true;
    assert(studio_inspector_visible(state));
    assert(effective_studio_workspace(state) == StudioWorkspace::Explore);
    state.design_view = false;
    state.inspector_open = true;
    assert(studio_inspector_visible(state));
}

void selecting_active_workspace_preserves_user_panel_choices() {
    StudioState state(workspace_project(), "workspace.json");
    for (auto workspace : {StudioWorkspace::Explore, StudioWorkspace::Experiment}) {
        state.workspace = workspace;
        state.inspector_open = workspace == StudioWorkspace::Explore;
        state.inspector_tab_request = -1;
        select_studio_workspace(state, workspace);
        assert(state.inspector_open == (workspace == StudioWorkspace::Explore));
        assert(state.inspector_tab_request == -1);
    }
}

// Catches navigation accidentally restarting physics or changing the view target.
void leaving_analysis_preserves_simulation_and_view() {
    StudioState state(workspace_project(), "workspace.json");
    state.session.begin_simulation();
    state.session.seek(2);
    state.session.set_speed(2.5);
    state.session.set_playing(true);
    state.render.camera = {.4, -.2, .1, 1.3, {3, 4, 5}};
    state.selected = 1;
    state.follow_selected = true;
    state.simulation_follow_id = "b";
    const auto document = project_document(state.session.project_for_save());
    const auto revision = state.session.project_revision();
    const auto checkpoints = state.session.checkpoint_count();
    const auto snapshot = state.session.snapshot();
    for (auto workspace : {StudioWorkspace::Experiment, StudioWorkspace::Explore}) {
        state.workspace = StudioWorkspace::Explore; // Analysis flags override the stored workspace.
        state.compare_modes = state.inspect_pixel = state.pixel_tab_active = state.select_pixel_tab = true;
        state.differences.pending = true;
        state.differences.index = 2;
        select_studio_workspace(state, workspace);
        assert(state.workspace == workspace && effective_studio_workspace(state) == workspace);
        assert(!state.compare_modes && !state.inspect_pixel && !state.pixel_tab_active && !state.select_pixel_tab);
        assert(!state.differences.is_open());
        assert(state.inspector_open == (workspace == StudioWorkspace::Experiment));
        assert(state.inspector_tab_request == (workspace == StudioWorkspace::Experiment ? 1 : 0));
        assert(state.session.mode() == SessionMode::Simulate && state.session.playing());
        assert(state.session.snapshot().time == snapshot.time && state.session.speed() == 2.5);
        assert(state.session.snapshot().bodies[1].position.x == snapshot.bodies[1].position.x);
        assert(state.session.snapshot().bodies[1].velocity.y == snapshot.bodies[1].velocity.y);
        assert(state.session.project_revision() == revision && state.session.checkpoint_count() == checkpoints);
        assert(project_document(state.session.project_for_save()) == document);
        assert(state.selected == 1 && state.follow_selected && state.simulation_follow_id == "b");
        assert(state.render.camera.yaw == .4 && state.render.camera.pitch == -.2);
        assert(state.render.camera.roll == .1 && state.render.camera.zoom == 1.3);
        assert(state.render.camera.target.x == 3 && state.render.camera.target.y == 4 && state.render.camera.target.z == 5);
    }
    state.design_view = true;
    state.workspace = StudioWorkspace::Experiment;
    select_studio_workspace(state, StudioWorkspace::Explore);
    assert(state.inspector_open && state.design_view);
}

void analysis_pauses_without_committing_velocity_or_moving_camera() {
    StudioState state(workspace_project(), "workspace.json");
    state.session.begin_simulation();
    state.session.seek(2);
    state.session.set_playing(true);
    state.render.camera.target = {3, 4, 5};
    state.velocity_drag = StudioState::VelocityDrag{};
    state.pending_delta = {.4, .5, .6};
    const auto document = project_document(state.session.project_for_save());
    select_studio_workspace(state, StudioWorkspace::Analyze);
    assert(state.workspace == StudioWorkspace::Analyze && state.inspector_open);
    assert(state.inspect_pixel && state.select_pixel_tab && state.inspector_tab_request == 2);
    assert(!state.session.playing() && state.session.snapshot().time == 2);
    assert(!state.velocity_drag && state.pending_delta.x == 0 && state.pending_delta.y == 0 && state.pending_delta.z == 0);
    assert(project_document(state.session.project_for_save()) == document);
    assert(state.render.camera.target.x == 3 && state.render.camera.target.y == 4 && state.render.camera.target.z == 5);
    state.pending_delta = {1, 2, 3};
    select_studio_workspace(state, StudioWorkspace::Analyze);
    assert(state.pending_delta.x == 0 && state.pending_delta.y == 0 && state.pending_delta.z == 0);
    select_studio_workspace(state, StudioWorkspace::Explore);
    assert(!state.session.playing() && state.session.snapshot().time == 2);
}

void analysis_pauses_collision_demo_and_replay() {
    StudioState state(make_solar_system_project(), "workspace.json");
    state.demos.activate(DemoPreset::Collision, state.session.project());
    state.demos.set_playing(true);
    state.collision_replay = StudioState::CollisionReplay{};
    select_studio_workspace(state, StudioWorkspace::Analyze);
    assert(state.demos.active() == DemoPreset::Collision && !state.demos.playing());
    assert(state.collision_replay && !state.collision_replay->playing);
    assert(state.session.mode() == SessionMode::Design);
}

void analysis_cancels_playback_after_camera_flight() {
    StudioState state(make_solar_system_project(),"flight.json");
    begin_studio_simulation(state);
    assert(state.camera_transition && state.camera_transition->resume_playback);
    select_studio_workspace(state,StudioWorkspace::Analyze);
    while(state.camera_transition)advance_studio(state,.5);
    assert(!state.session.playing());
    const auto time=state.session.snapshot().time;
    advance_studio(state,.1);
    assert(state.session.snapshot().time==time);
}

void workspace_switch_ends_sculpt_stroke() {
    StudioState state(workspace_project(), "workspace.json");
    RenderFrame frame;
    frame.image.width = 41;
    frame.image.height = 1;
    frame.body_index.assign(41, 0);
    frame.surface_uv.assign(41, {.5, .5});
    for (auto workspace : {StudioWorkspace::Experiment, StudioWorkspace::Analyze, StudioWorkspace::Explore}) {
        assert(state.sculpt_stroke.begin(frame, 0, 0, 0));
        select_studio_workspace(state, workspace);
        assert(state.sculpt_stroke.move(frame, 0, 20, 0).empty());
    }
}

void viewport_preserves_aspect_without_changing_camera_or_physics() {
    StudioState state(workspace_project(),"viewport.json");
    const auto document=project_document(state.session.project());
    state.render.camera={.3,.4,.1,.7,{1,2,3}};
    resize_studio_viewport(state,1440,900);
    assert(state.render.width==960 && state.render.height==600);
    resize_studio_viewport(state,960,640);
    assert(state.render.width==960 && state.render.height==640);
    assert(project_document(state.session.project())==document);
    assert(state.render.camera.yaw==.3 && state.render.camera.target.z==3);
    state.inspect_pixel=true;state.selected_pixel_x=20;state.selected_pixel_y=30;
    resize_studio_viewport(state,1600,900);
    assert(state.render.width==960 && state.render.height==640);
    assert(state.selected_pixel_x==20 && state.selected_pixel_y==30);
    state.inspect_pixel=false;state.pixel_tab_active=true;
    resize_studio_viewport(state,1600,900);
    assert(state.render.height==640);
    state.pixel_tab_active=false;
    resize_studio_viewport(state,1600,900);
    assert(state.render.height==540);
}

void opening_presentation_changes_only_the_view() {
    StudioState state(make_solar_system_project(),"opening.json");
    const auto document=project_document(state.session.project());
    initialize_studio_presentation(state);
    assert(state.render.celestial_sky && state.render.camera.pitch<-.5);
    assert(state.render.camera.target.x<0 && state.workspace==StudioWorkspace::Explore);
    assert(project_document(state.session.project())==document && !state.history.dirty());
    state.session.begin_simulation();state.render.camera={.2,.3,.4,.8,{4,5,6}};
    initialize_studio_presentation(state);
    assert(state.render.camera.pitch==.3 && state.render.camera.target.x==4);
    StudioState mission(make_experiment_mission("orbit-change"),"mission.json");
    const auto camera=mission.render.camera;
    initialize_studio_presentation(mission);
    assert(mission.render.camera.zoom==camera.zoom && mission.render.camera.target.x==camera.target.x);
}

void opening_saved_physical_scene_keeps_planets_visible() {
    StudioState source(make_solar_system_project(),"saved-scene.json");
    assert(apply_studio_celestial_preset(source,3));
    auto project=source.session.project();project.bodies[1].design.relief=3.01;
    const auto document=project_document(project);
    StudioState reopened(project_from_document(document),"saved-scene.json");
    initialize_studio_presentation(reopened);
    reopened.render.width=640;reopened.render.height=400;
    const auto input=make_studio_render_input(reopened);
    const auto frame=render_scene(input.project,input.snapshot,input.config);
    const auto sun=std::count(frame.body_index.begin(),frame.body_index.end(),0);
    const auto earth=std::count(frame.body_index.begin(),frame.body_index.end(),1);
    assert(sun>=100 && earth>=10 && "Saved physical scenes must open with visible bodies");
    assert(project_document(reopened.session.project())==document && !reopened.history.dirty());
    assert(std::abs(reopened.session.project().bodies[1].design.relief-3.01)<1e-12);
    assert(reopened.session.project().bodies[1].radius<.0001);
    const auto path=std::filesystem::temp_directory_path()/"planet-studio-opening-scene.json";
    {std::ofstream saved(path);saved<<document;}
    StudioState loaded(make_solar_system_project(),"empty.json");
    assert(load_studio_document(loaded,path,true));
    const auto loaded_input=make_studio_render_input(loaded);
    const auto loaded_frame=render_scene(loaded_input.project,loaded_input.snapshot,loaded_input.config);
    assert(std::count(loaded_frame.body_index.begin(),loaded_frame.body_index.end(),1)>=10 &&
        "Loading a saved physical scene must show Earth");
    assert(project_document(loaded.session.project())==document);
    std::filesystem::remove(path);
}
} // namespace

int main() {
    layout_adapts_without_panel_overflow();
    layout_sanitizes_invalid_dimensions();
    analysis_flags_determine_workspace_and_inspector_visibility();
    selecting_active_workspace_preserves_user_panel_choices();
    leaving_analysis_preserves_simulation_and_view();
    analysis_pauses_without_committing_velocity_or_moving_camera();
    analysis_pauses_collision_demo_and_replay();
    analysis_cancels_playback_after_camera_flight();
    workspace_switch_ends_sculpt_stroke();
    viewport_preserves_aspect_without_changing_camera_or_physics();
    opening_presentation_changes_only_the_view();
    opening_saved_physical_scene_keeps_planets_visible();
    std::cout << "Studio workspace layout and transitions passed\n";
}
