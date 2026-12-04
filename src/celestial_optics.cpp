#include "planet_sandbox/celestial_optics.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
namespace planet_sandbox {
namespace {
constexpr double pi=3.14159265358979323846;
using V=VisualVector;
V minus(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
V unit(V a){const double n=std::sqrt(dot(a,a));return {a.x/n,a.y/n,a.z/n};}
struct Disc {double x,y,r;};
double overlap(double a,double b,double d) {
    if(d>=a+b)return 0;
    if(d<=std::abs(a-b))return pi*std::min(a,b)*std::min(a,b);
    const double x=std::acos(std::clamp((d*d+a*a-b*b)/(2*d*a),-1.0,1.0));
    const double y=std::acos(std::clamp((d*d+b*b-a*a)/(2*d*b),-1.0,1.0));
    return a*a*x+b*b*y-.5*std::sqrt(std::max(0.0,(-d+a+b)*(d+a-b)*(d-a+b)*(d+a+b)));
}
std::uint32_t hash(std::uint32_t a){a^=a>>16;a*=0x7feb352dU;a^=a>>15;a*=0x846ca68bU;return a^(a>>16);}
}
SolarVisibility solar_visibility(V point,const OpticalBody& sun,const std::vector<OpticalBody>& bodies,const std::string& receiver) {
    SolarVisibility result;
    const V light=minus(sun.center,point);const double distance=std::sqrt(dot(light,light));
    if(!(sun.radius>0)||distance<=sun.radius)return result;
    const V forward=unit(light),right=unit(cross(forward,std::abs(forward.y)<.9?V{0,1,0}:V{1,0,0})),up=cross(right,forward);
    const double alpha=std::asin(sun.radius/distance);
    std::vector<Disc> discs;
    for(const auto& body:bodies) {
        if(body.id==receiver||body.id==sun.id||body.radius<=0)continue;
        const V delta=minus(body.center,point);const double d=std::sqrt(dot(delta,delta));
        const double along=dot(delta,forward);
        if(along<=0||d-body.radius>=distance)continue;
        if(d<=body.radius){result.fraction=0;result.occluders.push_back(body.id);return result;}
        const double angle=std::atan2(std::sqrt(std::max(0.0,d*d-along*along)),along);
        const double beta=std::asin(std::min(1.0,body.radius/d));
        if(angle>=alpha+beta)continue;
        result.occluders.push_back(body.id);
        if(beta>=angle+alpha){result.fraction=0;return result;}
        const double radial=std::hypot(dot(delta,right),dot(delta,up));
        const double factor=radial>0?angle/(radial*alpha):0;
        discs.push_back({dot(delta,right)*factor,dot(delta,up)*factor,beta/alpha});
    }
    if(discs.empty())return result;
    if(discs.size()==1) {
        result.fraction=std::clamp(1-overlap(1,discs[0].r,std::hypot(discs[0].x,discs[0].y))/pi,0.0,1.0);
        return result;
    }
    // Integrate the union of horizontal disc intervals in source-disc angular
    // coordinates. Overlapping blockers cover a source point only once.
    constexpr int slices=128;double area=0;
    for(int i=0;i<slices;++i) {
        const double y=-1+(i+.5)*2/slices,edge=std::sqrt(1-y*y);
        std::vector<std::pair<double,double>> intervals;
        for(const auto& d:discs) {
            const double q=d.r*d.r-(y-d.y)*(y-d.y);if(q<=0)continue;
            const double half=std::sqrt(q),a=std::max(-edge,d.x-half),b=std::min(edge,d.x+half);
            if(b>a)intervals.push_back({a,b});
        }
        std::sort(intervals.begin(),intervals.end());double end=-edge;
        for(const auto& v:intervals){area+=std::max(0.0,v.second-std::max(v.first,end))*2/slices;end=std::max(end,v.second);}
    }
    result.fraction=std::clamp(1-area/pi,0.0,1.0);return result;
}
std::array<double,3> display_transform(std::array<double,3> color,double exposure,bool tone) {
    if(!std::isfinite(exposure)||exposure<-20||exposure>20)throw std::invalid_argument("Exposure must be -20..20 EV");
    for(auto& c:color){c=std::max(0.0,c)*std::exp2(exposure);if(tone)c=c/(1+c);}
    return color;
}
std::array<double,3> directional_sky(V direction,double pixel_angle) {
    const auto d=unit(direction);
    // Fixed celestial directions from a deterministic equal-area distribution.
    // The sky is attached to world directions, not viewport pixel coordinates.
    const double haze=.001+.0003*(1+d.y);
    std::array<double,3> color{haze*.6,haze*.8,haze};
    const double u=std::atan2(d.z,d.x)/(2*pi)+.5,v=std::acos(std::clamp(d.y,-1.0,1.0))/pi;
    constexpr int cols=512,rows=256;
    const int cx=int(u*cols),cy=int(v*rows);
    for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i) {
        const int x=(cx+i+cols)%cols,y=cy+j;if(y<0||y>=rows)continue;
        const auto h=hash(std::uint32_t(x)+std::uint32_t(y)*cols+97);
        if(h%173!=0)continue;
        const double su=(x+.2+double((h>>8)&255)/425)/cols;
        const double sv=(y+.2+double((h>>16)&255)/425)/rows;
        const double du=std::remainder(u-su,1.0)*2*pi*std::sin(v*pi),dv=(v-sv)*pi;
        const double width=std::max(.00045,pixel_angle*.65);
        const double value=std::exp(-(du*du+dv*dv)/(2*width*width))*.65;
        color[0]+=value;color[1]+=value*.92;color[2]+=value*(.8+double(h&255)/500);
    }
    return color;
}
}
