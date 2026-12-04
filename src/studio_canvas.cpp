#include "planet_sandbox/studio_ui.h"
#include "planet_sandbox/planet_visual.h"
#include "planet_sandbox/celestial_dynamics.h"
#include <algorithm>
#include <cmath>

namespace planet_sandbox {
namespace {
constexpr double pi=3.14159265358979323846,tan_half_fov=.41421356237309503;
using V=VisualVector;
V add(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
V scale(V a,double s){return {a.x*s,a.y*s,a.z*s};}
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
V radial(Vec2 uv){return {std::sin(pi*uv.y)*std::cos(2*pi*uv.x),std::cos(pi*uv.y),std::sin(pi*uv.y)*std::sin(2*pi*uv.x)};}
std::optional<Vec2> picked(const RenderFrame& frame,int body,int x,int y) {
    if(x<0||y<0||x>=frame.image.width||y>=frame.image.height)return {};
    const auto p=std::size_t(y)*frame.image.width+x;
    if(p>=frame.body_index.size()||p>=frame.surface_uv.size()||frame.body_index[p]!=body||frame.surface_uv[p].x<0)return {};
    return frame.surface_uv[p];
}
bool editable(const StudioState& s) {
    return s.design_view && s.design_tab_active && s.session.project().solar_system &&
        s.session.mode()==SessionMode::Design && !s.camera_transition && !s.compare_baseline &&
        !s.compare_modes && !s.inspect_pixel && !s.pixel_tab_active && s.demos.active()==DemoPreset::None &&
        s.canvas_tool==StudioCanvasTool::MoveStorm;
}
} // namespace

std::optional<Vec2> studio_surface_position(const StudioRenderInput& input,const RenderFrame& frame,int body,Vec2 uv) {
    if(body<0||body>=int(input.project.bodies.size())||frame.panel_count!=1)return {};
    const auto& spec=input.project.bodies[body];
    const auto found=std::find_if(input.snapshot.bodies.begin(),input.snapshot.bodies.end(),
        [&](const auto& b){return b.id==spec.id;});
    if(found==input.snapshot.bodies.end())return {};
    auto n=radial(uv);const double spin=input.snapshot.time*.45;
    n={n.x*std::cos(spin)+n.z*std::sin(spin),n.y,-n.x*std::sin(spin)+n.z*std::cos(spin)};
    if(spec.kind==BodyKind::Uranus) {
        const double tilt=(98+spec.design.axis_tilt_offset)*pi/180;
        const V t{n.x*std::cos(tilt)-n.y*std::sin(tilt),n.x*std::sin(tilt)+n.y*std::cos(tilt),n.z};
        n={t.x*std::cos(.35)+t.z*std::sin(.35),t.y,-t.x*std::sin(.35)+t.z*std::cos(.35)};
    }
    if(spec.rotation_period!=0) {
        auto raw=radial(uv);auto axis=rotate_body_direction(spec,input.snapshot.time,{raw.x,-raw.z,raw.y});n={axis.x,axis.y,axis.z};
    }
    const auto& c=input.config.camera;const double yaw=c.yaw,pitch=c.pitch;
    const V view{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
    V right{std::cos(yaw),0,-std::sin(yaw)},up{-std::sin(yaw)*std::sin(pitch),std::cos(pitch),-std::cos(yaw)*std::sin(pitch)};
    const auto r=right,u=up;
    right=add(scale(r,std::cos(c.roll)),scale(u,std::sin(c.roll)));
    up=add(scale(u,std::cos(c.roll)),scale(r,-std::sin(c.roll)));
    const double distance=input.project.view_extent*1.35/tan_half_fov*c.zoom;
    const auto project_layer=[&](double radius,bool cloud)->std::optional<std::pair<Vec2,double>> {
      const V world=add({found->position.x-c.target.x,found->position.y-c.target.y,found->position.z-c.target.z},
                        scale(n,visible_body_radius(input.project,spec,found->radius,input.config.true_scale)*radius));
    const V to_camera=add(scale(view,distance),scale(world,-1));
      if(dot(n,to_camera)<=0)return {};
    const double depth=distance-dot(world,view);if(depth<input.config.near_clip)return {};
    const double projection=frame.image.height/(2*tan_half_fov*depth);
    const Vec2 point{frame.image.width*.5+dot(world,right)*projection,frame.image.height*.5-dot(world,up)*projection};
      const auto hit=picked(frame,body,int(point.x),int(point.y));
      if(!hit)return {};
      const auto at=std::size_t(int(point.y))*frame.image.width+int(point.x);
      if(!frame.surface_cloud.empty() && bool(frame.surface_cloud[at])!=cloud)return {};
      const double score=dot(radial(*hit),radial(uv));
      if(score<std::cos(.14))return {};
      return std::pair<Vec2,double>{point,score};
    };
    auto best=project_layer(solar_shape_multiplier(spec.kind,uv.x,uv.y,spec.design,
        spec.kind==BodyKind::Venus?SolarShapeLayer::VenusRadar:SolarShapeLayer::Visible),false);
    if((spec.kind==BodyKind::Earth||spec.kind==BodyKind::Venus)&&spec.design.cloud_opacity>0) {
        double cloud=solar_shape_multiplier(spec.kind,uv.x,uv.y,spec.design);
        if(spec.kind==BodyKind::Earth) {
            double sculpt=0;for(float value:spec.design.sculpt_visible)sculpt=std::max(sculpt,double(value));
            cloud=1+.012*spec.design.relief+sculpt+spec.design.cloud_altitude;
        }
        const auto candidate=project_layer(cloud,true);
        if(candidate&&(!best||candidate->second>best->second))best=candidate;
    }
    return best?std::optional<Vec2>{best->first}:std::nullopt;
}

std::vector<std::optional<Vec2>> studio_surface_outline(const StudioRenderInput& input,const RenderFrame& frame,
                                                        int body,Vec2 center,double radius) {
    std::vector<std::optional<Vec2>> out;out.reserve(65);
    const V n=radial(center),along{-std::sin(2*pi*center.x),0,std::cos(2*pi*center.x)};
    const V down{std::cos(pi*center.y)*std::cos(2*pi*center.x),-std::sin(pi*center.y),std::cos(pi*center.y)*std::sin(2*pi*center.x)};
    for(int i=0;i<=64;++i) {
        const double angle=2*pi*i/64;
        const V p=add(scale(n,std::cos(radius)),scale(add(scale(along,std::cos(angle)),scale(down,std::sin(angle))),std::sin(radius)));
        double u=std::atan2(p.z,p.x)/(2*pi);u-=std::floor(u);
        out.push_back(studio_surface_position(input,frame,body,{u,std::acos(std::clamp(p.y,-1.0,1.0))/pi}));
    }
    return out;
}

bool begin_studio_storm_drag(StudioState& s,const StudioRenderInput& input,const RenderFrame& frame,int x,int y) {
    if(!editable(s)||s.storm_drag)return false;
    const auto& body=s.session.project().bodies[s.selected];
    if(body.kind!=BodyKind::Jupiter&&body.kind!=BodyKind::Neptune)return false;
    const auto& d=input.project.bodies[s.selected].design;
    const auto& current=body.design;
    if(d.storm_longitude!=current.storm_longitude||d.storm_latitude!=current.storm_latitude||
       d.storm_scale!=current.storm_scale||d.storm_aspect!=current.storm_aspect||d.band_warp!=current.band_warp||
       d.storm_influence!=current.storm_influence||d.relief!=current.relief||
       d.belt_relief!=current.belt_relief||d.storm_relief!=current.storm_relief||
       d.sculpt_visible!=current.sculpt_visible)return false;
    const auto position=studio_surface_position(input,frame,s.selected,{d.storm_longitude,d.storm_latitude});
    if(!position||std::hypot(position->x-x,position->y-y)>16)return false;
    s.history.finish();s.sculpt_stroke.end();
    s.storm_drag=StudioState::StormDrag{s.selected,s.scene_generation,s.session.project_revision(),
        "storm-drag-"+std::to_string(s.session.project_revision()),input.config.camera};
    return true;
}

bool move_studio_storm_drag(StudioState& s,const StudioRenderInput& input,const RenderFrame& frame,int x,int y) {
    if(!s.storm_drag)return false;
    const auto drag=*s.storm_drag;
    const auto& camera=input.config.camera;
    if(!editable(s)||s.selected!=drag.body||s.scene_generation!=drag.generation||
       s.session.project_revision()!=drag.expected_revision||camera.yaw!=drag.camera.yaw||
       camera.pitch!=drag.camera.pitch||camera.zoom!=drag.camera.zoom) {
        finish_studio_storm_drag(s);return false;
    }
    const auto uv=picked(frame,s.selected,x,y);if(!uv)return false;
    auto next=s.session.project();auto& d=next.bodies[s.selected].design;
    d.storm_longitude=uv->x-std::floor(uv->x);d.storm_latitude=std::clamp(uv->y,.08,.92);
    if(d.storm_influence==0)d.storm_influence=.1;
    const auto id=next.bodies[s.selected].id;
    const bool changed=apply_studio_edit(s,std::move(next),"Move storm",id,drag.group);
    if(s.storm_drag)s.storm_drag->expected_revision=s.session.project_revision();
    return changed;
}

void finish_studio_storm_drag(StudioState& s) {
    if(s.storm_drag){s.storm_drag.reset();s.history.finish();}
}
} // namespace planet_sandbox
