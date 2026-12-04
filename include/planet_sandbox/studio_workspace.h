#pragma once
namespace planet_sandbox {
enum class StudioWorkspace { Explore, Experiment, Analyze };
struct StudioLayout {
    float navigation_width=0, inspector_width=0, scene_width=0;
    float body_height=0, timeline_height=0;
    bool compact_navigation=false;
};
struct StudioState;
StudioLayout studio_layout(float width,float height,bool navigation_open,bool inspector_open);
void select_studio_workspace(StudioState& state,StudioWorkspace workspace);
StudioWorkspace effective_studio_workspace(const StudioState& state);
bool studio_inspector_visible(const StudioState& state);
void resize_studio_viewport(StudioState& state,float width,float height);
void initialize_studio_presentation(StudioState& state);
} // namespace planet_sandbox
