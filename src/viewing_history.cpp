#include "planet_sandbox/viewing_history.h"
#include "planet_sandbox/celestial_optics.h"
#include <algorithm>
#include <cmath>
namespace planet_sandbox {
namespace {
using V=VisualVector;constexpr double tangent=.41421356237309503;
V add(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}V scale(V a,double k){return {a.x*k,a.y*k,a.z*k};}
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
struct Camera {V view,right,up,eye;double scale;
    Camera(const RenderConfig& c,double extent):view{std::sin(c.camera.yaw)*std::cos(c.camera.pitch),std::sin(c.camera.pitch),std::cos(c.camera.yaw)*std::cos(c.camera.pitch)},right{std::cos(c.camera.yaw),0,-std::sin(c.camera.yaw)},up{-std::sin(c.camera.yaw)*std::sin(c.camera.pitch),std::cos(c.camera.pitch),-std::cos(c.camera.yaw)*std::sin(c.camera.pitch)},scale(c.height/(2*tangent)) {
        const auto r=right,u=up;
        right=add(planet_sandbox::scale(r,std::cos(c.camera.roll)),planet_sandbox::scale(u,std::sin(c.camera.roll)));
        up=add(planet_sandbox::scale(u,std::cos(c.camera.roll)),planet_sandbox::scale(r,-std::sin(c.camera.roll)));
        eye=add({c.camera.target.x,c.camera.target.y,c.camera.target.z},planet_sandbox::scale(view,extent*1.35/tangent*c.camera.zoom));
    }
};
}
std::size_t accumulate_viewing_history(RenderFrame& f,const RenderConfig& c,double extent,
    const RenderFrame& p,const RenderConfig& o,double old_extent,double time,double old_time) {
    if(!c.temporal_view||c.trace_x>=0||time!=old_time||f.panel_count!=1||p.panel_count!=1||
       c.width!=o.width||c.height!=o.height||f.image.width!=p.image.width||f.image.height!=p.image.height||
       c.sampling!=o.sampling||c.true_scale!=o.true_scale||c.exposure_ev!=o.exposure_ev||c.tone_mapping!=o.tone_mapping||
       c.eclipses!=o.eclipses||c.photographic!=o.photographic||c.bloom!=o.bloom||
       c.shadows!=o.shadows||c.high_frequency!=o.high_frequency||
       f.depth.size()!=f.body_index.size()||p.depth.size()!=p.body_index.size()||
       f.linear_rgb.size()!=f.body_index.size()*3||p.linear_rgb.size()!=p.body_index.size()*3)return 0;
    const Camera now(c,extent),old(o,old_extent);const auto fresh=f.linear_rgb;std::size_t used=0;
    for(int y=1;y<c.height-1;++y)for(int x=1;x<c.width-1;++x) {
        const auto pixel=std::size_t(y)*c.width+x;
        if(f.body_index[pixel]<0||!std::isfinite(f.depth[pixel]))continue;
        const V ray=add(scale(now.view,-1),add(scale(now.right,(x+.5-c.width*.5)/now.scale),scale(now.up,(c.height*.5-y-.5)/now.scale)));
        const auto world=add(now.eye,scale(ray,f.depth[pixel]));
        const auto relative=add(world,scale(old.eye,-1));const double depth=-dot(relative,old.view);if(depth<=o.near_clip)continue;
        const int px=int(o.width*.5+dot(relative,old.right)*old.scale/depth),py=int(o.height*.5-dot(relative,old.up)*old.scale/depth);
        if(px<0||py<0||px>=o.width||py>=o.height)continue;const auto previous=std::size_t(py)*o.width+px;
        if(p.body_index[previous]!=f.body_index[pixel]||!std::isfinite(p.depth[previous])||
           std::abs(p.depth[previous]-depth)>std::max(c.near_clip,.004*depth))continue;
        bool silhouette=false;
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)if(f.body_index[(y+dy)*c.width+x+dx]!=f.body_index[pixel])silhouette=true;
        if(silhouette)continue; // disoccluded boundaries never accumulate stale coverage
        for(int channel=0;channel<3;++channel) {
            double low=fresh[pixel*3+channel],high=low;
            for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx) {
                const double v=fresh[((y+dy)*c.width+x+dx)*3+channel];low=std::min(low,v);high=std::max(high,v);
            }
            f.linear_rgb[pixel*3+channel]=float(.8*fresh[pixel*3+channel]+.2*std::clamp(double(p.linear_rgb[previous*3+channel]),low,high));
        }
        const auto mapped=display_transform({f.linear_rgb[pixel*3],f.linear_rgb[pixel*3+1],f.linear_rgb[pixel*3+2]},c.exposure_ev,c.tone_mapping);
        for(int ch=0;ch<3;++ch)f.image.rgb[pixel*3+ch]=std::uint8_t(std::round(255*std::pow(std::clamp(mapped[ch],0.0,1.0),1/2.2)));
        ++used;
    }
    return used;
}
}
