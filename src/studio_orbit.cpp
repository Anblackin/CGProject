#include "planet_sandbox/studio_theme.h"
#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/solar_system.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
namespace planet_sandbox {
namespace {
constexpr double tangent=.41421356237309503;
struct V {double x,y,z;};
V add(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
V scale(V a,double b){return {a.x*b,a.y*b,a.z*b};}
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
struct Camera {
    V view,right,up,position;
    double image_scale;
    Camera(const StudioRenderInput& input,const RenderFrame& frame) {
        const auto& c=input.config.camera;
        view={std::sin(c.yaw)*std::cos(c.pitch),std::sin(c.pitch),std::cos(c.yaw)*std::cos(c.pitch)};
        right={std::cos(c.yaw),0,-std::sin(c.yaw)};
        up={-std::sin(c.yaw)*std::sin(c.pitch),std::cos(c.pitch),-std::cos(c.yaw)*std::sin(c.pitch)};
        const auto r=right,u=up;
        right=add(scale(r,std::cos(c.roll)),scale(u,std::sin(c.roll)));
        up=add(scale(u,std::cos(c.roll)),scale(r,-std::sin(c.roll)));
        position=add({c.target.x,c.target.y,c.target.z},scale(view,input.project.view_extent*1.35/tangent*c.zoom));
        image_scale=frame.image.height/(2*tangent);
    }
};
bool available(const StudioState& s) {
    return s.session.mode()==SessionMode::Simulate && !s.session.playing() &&
        s.demos.active()!=DemoPreset::Collision && !s.camera_transition && !s.design_view &&
        !s.inspect_pixel && !s.pixel_tab_active && !s.compare_modes;
}
bool same_camera(const RenderCamera& a,const RenderCamera& b) {
    return a.yaw==b.yaw && a.pitch==b.pitch && a.roll==b.roll && a.zoom==b.zoom && a.target.x==b.target.x && a.target.y==b.target.y && a.target.z==b.target.z;
}
std::string prediction_key(const StudioState& s) {
    std::string key;
    const auto add=[&](auto value){key.append(reinterpret_cast<const char*>(&value),sizeof(value));};
    add(s.session.project_revision());add(s.scene_generation);add(s.session.snapshot().time);
    add(s.selected);add(s.pending_delta.x);add(s.pending_delta.y);add(s.pending_delta.z);add(s.prediction_horizon);
    return key;
}
const char* event_name(OrbitEventKind kind) {
    switch(kind) {
        case OrbitEventKind::ClosestApproach:return "Closest approach";
        case OrbitEventKind::Periapsis:return "Periapsis";
        case OrbitEventKind::Apoapsis:return "Apoapsis";
        case OrbitEventKind::Escape:return "Unbound (two-body estimate)";
        case OrbitEventKind::Collision:return "Collision";
    }
    return "Event";
}
}
std::optional<Vec2> studio_orbit_project(const StudioRenderInput& input,const RenderFrame& frame,WorldVec3 world) {
    if(frame.panel_count!=1||frame.image.width<=0||frame.image.height<=0)return {};
    const Camera c(input,frame);
    const V relative={world.x-c.position.x,world.y-c.position.y,world.z-c.position.z};
    const double depth=-dot(relative,c.view);if(depth<input.config.near_clip)return {};
    return Vec2{frame.image.width*.5+dot(relative,c.right)*c.image_scale/depth,
                frame.image.height*.5-dot(relative,c.up)*c.image_scale/depth};
}
std::optional<WorldVec3> studio_orbit_world(const StudioRenderInput& input,const RenderFrame& frame,Vec2 pixel) {
    if(frame.panel_count!=1||frame.image.width<=0||frame.image.height<=0)return {};
    const Camera c(input,frame);
    const auto ray=add(scale(c.view,-1),add(scale(c.right,(pixel.x-frame.image.width*.5)/c.image_scale),
                                         scale(c.up,(frame.image.height*.5-pixel.y)/c.image_scale)));
    const auto& target=input.config.camera.target;
    const double distance=dot(V{target.x-c.position.x,target.y-c.position.y,target.z-c.position.z},c.view)/dot(ray,c.view);
    if(distance<=0)return {};
    return WorldVec3{c.position.x+distance*ray.x,c.position.y+distance*ray.y,c.position.z+distance*ray.z};
}
std::optional<StudioVelocityHandle> studio_velocity_handle(const StudioState& s,const StudioRenderInput& input,const RenderFrame& frame) {
    if(!available(s)||!s.velocity_tool||input.snapshot.time!=s.session.snapshot().time||
       s.selected<0||s.selected>=int(input.project.bodies.size()))return {};
    const auto& id=s.session.project().bodies[s.selected].id;
    if(input.project.bodies[s.selected].id!=id)return {};
    const auto body=std::find_if(input.snapshot.bodies.begin(),input.snapshot.bodies.end(),[&](const auto& b){return b.id==id;});
    if(body==input.snapshot.bodies.end())return {};
    const auto origin=studio_orbit_project(input,frame,body->position);if(!origin)return {};
    const Camera camera(input,frame);
    const double world_pixel=-dot(V{body->position.x-camera.position.x,body->position.y-camera.position.y,body->position.z-camera.position.z},camera.view)/camera.image_scale;
    const double minimum=input.project.units==SimulationUnits::Astronomical?.0001:.15;
    const double factor=s.velocity_drag?s.velocity_drag->scale:world_pixel*65/std::max(minimum,std::hypot(body->velocity.x,body->velocity.y,body->velocity.z));
    const auto tip=studio_orbit_project(input,frame,{body->position.x+(body->velocity.x+s.pending_delta.x)*factor,
                                                   body->position.y+(body->velocity.y+s.pending_delta.y)*factor,body->position.z+(body->velocity.z+s.pending_delta.z)*factor});
    if(!tip)return {};
    return StudioVelocityHandle{*origin,*tip,factor};
}
bool begin_studio_velocity_drag(StudioState& s,const StudioRenderInput& input,const RenderFrame& frame,Vec2 pixel) {
    if(s.velocity_drag)return false;
    const auto handle=studio_velocity_handle(s,input,frame);
    if(!handle||std::hypot(pixel.x-handle->tip.x,pixel.y-handle->tip.y)>16)return false;
    const auto& id=s.session.project().bodies[s.selected].id;
    const auto body=std::find_if(input.snapshot.bodies.begin(),input.snapshot.bodies.end(),[&](const auto& b){return b.id==id;});
    s.velocity_drag=StudioState::VelocityDrag{s.selected,s.scene_generation,input.snapshot.time,handle->scale,
                                             body->position,body->velocity,
                                             {body->position.x+(body->velocity.x+s.pending_delta.x)*handle->scale,
                                              body->position.y+(body->velocity.y+s.pending_delta.y)*handle->scale,
                                              body->position.z+(body->velocity.z+s.pending_delta.z)*handle->scale},input.config.camera};
    return true;
}
bool move_studio_velocity_drag(StudioState& s,const StudioRenderInput& input,const RenderFrame& frame,Vec2 pixel) {
    if(!s.velocity_drag)return false;
    const auto& d=*s.velocity_drag;
    if(!available(s)||d.body!=s.selected||d.generation!=s.scene_generation||d.time!=s.session.snapshot().time||
       d.time!=input.snapshot.time||!same_camera(d.camera,input.config.camera)||!same_camera(d.camera,s.render.camera)) {
        finish_studio_velocity_drag(s,false);return false;
    }
    const Camera c(input,frame);
    const V ray=add(scale(c.view,-1),add(scale(c.right,(pixel.x-frame.image.width*.5)/c.image_scale),scale(c.up,(frame.image.height*.5-pixel.y)/c.image_scale)));
    const double depth=dot(V{d.tip.x-c.position.x,d.tip.y-c.position.y,d.tip.z-c.position.z},c.view)/dot(ray,c.view);
    if(depth<=0)return false;
    const auto world=add(c.position,scale(ray,depth));
    const WorldVec3 delta{(world.x-d.position.x)/d.scale-d.velocity.x,(world.y-d.position.y)/d.scale-d.velocity.y,(world.z-d.position.z)/d.scale-d.velocity.z};
    if(!std::isfinite(delta.x)||!std::isfinite(delta.y)||!std::isfinite(delta.z)||std::hypot(delta.x,delta.y,delta.z)>10000)return false;
    s.pending_delta=delta;return true;
}
bool commit_studio_impulse(StudioState& s) {
    if(!available(s))return false;
    try {
        const auto& id=s.session.project().bodies[s.selected].id;
        const auto before=s.session.project_revision();
        s.session.apply_impulse(id,s.pending_delta);
        if(before==s.session.project_revision())return false;
        s.history.finish();s.history.record(s.session.project(),"Velocity intervention",id);s.history.finish();
        s.pending_delta={};s.prediction.reset();s.prediction_key.clear();++s.scene_generation;
        s.notice="Velocity changed. Original branch is preserved.";return true;
    }catch(const std::exception& e){s.notice=e.what();return false;}
}
void finish_studio_velocity_drag(StudioState& s,bool commit) {
    if(!s.velocity_drag)return;
    const auto d=*s.velocity_drag;s.velocity_drag.reset();
    if(commit && d.body==s.selected && d.time==s.session.snapshot().time && d.generation==s.scene_generation) {
        if(!commit_studio_impulse(s))s.pending_delta={};
    }else s.pending_delta={};
}
void update_studio_prediction(StudioState& s) {
    std::string context;
    const auto add=[&](auto value){context.append(reinterpret_cast<const char*>(&value),sizeof(value));};
    add(s.selected);add(s.scene_generation);add(s.session.snapshot().time);add(s.session.mode());
    if(!s.orbit_context.empty() && s.orbit_context!=context) {
        finish_studio_velocity_drag(s,false);s.pending_delta={};
    }
    s.orbit_context=context;
    const bool enabled=available(s);
    const auto key=enabled?prediction_key(s):std::string{};
    if(s.prediction_job.valid() && s.prediction_job.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try {
            auto prediction=s.prediction_job.get();
            if(enabled && key==s.prediction_running_key){s.prediction=std::move(prediction);s.prediction_key=key;}
        }catch(const std::exception& e){s.notice=e.what();s.prediction_key=key;}
    }
    if(!enabled){s.prediction.reset();s.prediction_key.clear();return;}
    if(s.prediction_key!=key)s.prediction.reset();
    if(s.prediction_job.valid()||s.prediction_key==key)return;
    try {
        std::optional<VelocityImpulse> pending;
        if(s.pending_delta.x!=0||s.pending_delta.y!=0||s.pending_delta.z!=0)pending=VelocityImpulse{s.session.snapshot().time,s.session.project().bodies[s.selected].id,s.pending_delta};
        auto input=s.session.prediction_input(pending);
        const double duration=std::min(s.prediction_horizon,
            simulation_time_limit(s.session.project())-s.session.snapshot().time);
        if(duration<=0) {
            s.prediction=predict_orbit(*input.simulation,s.prediction_horizon,96,input.future);
            s.prediction_key=key;
            return;
        }
        s.prediction_running_key=key;
        s.prediction_job=std::async(std::launch::async,[input=std::move(input),duration]() mutable {
            return predict_orbit(*input.simulation,duration,96,input.future);
        });
    }catch(const std::exception& e){s.notice=e.what();s.prediction_key=key;}
}
void draw_studio_orbit_controls(StudioState& s) {
    if(s.demos.active()==DemoPreset::Collision)return;
    ImGui::SeparatorText("Orbit experiment");
    if(s.session.pending_time()>.01)ImGui::Text("Catching up: %.3f simulation units",s.session.pending_time());
    if(s.session.playing()) {ImGui::TextWrapped("Pause to change velocity and preview a future orbit.");return;}
    ImGui::Checkbox("Drag velocity arrow",&s.velocity_tool);
    ImGui::TextWrapped("Drag edits in the screen plane. Numeric X/Y/Z edits use world axes. Right drag rotates.");
    double values[3]={s.pending_delta.x,s.pending_delta.y,s.pending_delta.z};
    const bool changed_x=ImGui::InputDouble("Delta vx",&values[0],.01,.1,"%.5f");
    const bool changed_y=ImGui::InputDouble("Delta vy",&values[1],.01,.1,"%.5f");
    const bool changed_z=ImGui::InputDouble("Delta vz",&values[2],.001,.01,"%.6f");
    if(changed_x||changed_y||changed_z) {
        if(std::isfinite(values[0])&&std::isfinite(values[1])&&std::isfinite(values[2])&&std::hypot(values[0],values[1],values[2])<=10000)s.pending_delta={values[0],values[1],values[2]};
    }
    if(ImGui::Button("Apply velocity change"))commit_studio_impulse(s);
    ImGui::SameLine();if(ImGui::Button("Clear delta"))s.pending_delta={};
    if(s.session.project().experiment) {
        if(ImGui::Button("Undo last intervention") && s.session.undo_impulse()) {
            s.pending_delta={};++s.scene_generation;
            s.history.finish();s.history.record(s.session.project(),"Undo intervention");s.history.finish();
        }
        if(s.session.project().experiment) {
            ImGui::Text("%zu interventions",s.session.project().experiment->impulses.size());
            for(std::size_t i=0;i<s.session.project().experiment->impulses.size();++i) {
                const auto event=s.session.project().experiment->impulses[i];ImGui::PushID(int(i));
                if(ImGui::SmallButton(("t="+std::to_string(event.time)).c_str()))seek_studio_time(s,event.time);
                ImGui::SameLine();ImGui::Text("%s dv=(%.5f, %.5f, %.5f)",event.body.c_str(),event.delta.x,event.delta.y,event.delta.z);ImGui::PopID();
            }
        }
    }
    float horizon=float(s.prediction_horizon);
    if(ImGui::SliderFloat("Predict ahead",&horizon,.5f,32.0f,"%.1f"))s.prediction_horizon=horizon;
    ImGui::TextDisabled("Cyan: predicted. Orange: reference branch.");
    if(!s.prediction) {ImGui::TextDisabled("Computing prediction...");return;}
    ImGui::TextWrapped("Events are sampled estimates. Unbound uses a two-body approximation.");
    const std::string id=s.session.project().bodies[s.selected].id;
    int shown=0;
    const bool pending=s.pending_delta.x!=0||s.pending_delta.y!=0||s.pending_delta.z!=0;
    for(const auto& e:s.prediction->events)if(e.body==id||e.other==id) {
        ImGui::PushID(shown++);
        ImGui::BeginDisabled(pending);
        if(ImGui::SmallButton(("t="+std::to_string(e.time)).c_str()))seek_studio_time(s,e.time);
        ImGui::EndDisabled();ImGui::SameLine();ImGui::TextWrapped("%s: %s / %s",event_name(e.kind),e.body.c_str(),e.other.c_str());
        ImGui::PopID();if(shown>=12)break;
    }
    if(pending)ImGui::TextWrapped("Apply or clear the pending change before jumping to an event.");
}
}
