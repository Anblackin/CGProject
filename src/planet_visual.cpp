#include "planet_sandbox/planet_visual.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>

namespace planet_sandbox {
namespace {
constexpr double pi = 3.14159265358979323846;
double wrap(double u) { return u - std::floor(u); }

double stretch_latitude(double v, double center, double factor) {
    const double side = v < center ? center : 1.0 - center;
    const double x = (v - center) / side;
    return center + side * factor * x / (1.0 + (factor - 1.0) * std::abs(x));
}

// Positive piecewise derivatives preserve order. Cubic Hermite interpolation
// smooths the joins without folding the local source/destination corridor.
double monotone_map(double x, const std::array<double, 5>& from, const std::array<double, 5>& to) {
    if (x <= from[0] || x >= from[4]) return x;
    std::array<double, 4> slope{}; std::array<double, 5> tangent{};
    for (int i=0;i<4;++i) slope[i]=(to[i+1]-to[i])/(from[i+1]-from[i]);
    tangent[0]=std::min(1.0,slope[0]);tangent[4]=std::min(1.0,slope[3]);
    for(int i=1;i<4;++i) tangent[i]=2*slope[i-1]*slope[i]/(slope[i-1]+slope[i]);
    int i=0;while(x>from[i+1] && i<3)++i;
    const double h=from[i+1]-from[i],t=(x-from[i])/h;
    return (2*t*t*t-3*t*t+1)*to[i]+(t*t*t-2*t*t+t)*h*tangent[i]+
           (-2*t*t*t+3*t*t)*to[i+1]+(t*t*t-t*t)*h*tangent[i+1];
}

double compact_weight(double distance, double inner, double outer) {
    if (distance<=inner) return 1;
    if (distance>=outer) return 0;
    const double t=(distance-inner)/(outer-inner);
    return 1-t*t*(3-2*t);
}

Vec2 local_storm_uv(double u,double v,double source_u,double source_v,const DesignOverrides& d) {
    const double size=std::max(.15,d.storm_scale),aspect=std::sqrt(d.storm_aspect);
    const double base_u=.07,base_v=.055;
    const double target_v=std::min(base_v*size/aspect,.7*std::min(d.storm_latitude,1-d.storm_latitude));
    const double source_h=std::min(base_v,.7*std::min(source_v,1-source_v));
    const double low=std::max(0.0,std::min(source_v-source_h,d.storm_latitude-target_v)-d.storm_influence);
    const double high=std::min(1.0,std::max(source_v+source_h,d.storm_latitude+target_v)+d.storm_influence);
    // Latitude first: an identity blend with a monotone map stays monotone.
    const double longitude_distance=std::abs(std::remainder(u-d.storm_longitude,1.0));
    const double longitude_weight=compact_weight(longitude_distance,.18,.49);
    const double latitude=monotone_map(v,{low,d.storm_latitude-target_v,d.storm_latitude,
                                         d.storm_latitude+target_v,high},
                                       {low,source_v-source_h,source_v,source_v+source_h,high});
    v+=(latitude-v)*longitude_weight;
    const double target_u=source_u+std::remainder(d.storm_longitude-source_u,1.0);
    double x=source_u+std::remainder(u-source_u,1.0);
    // Unwrap onto one circle around the corridor midpoint. Its fixed endpoints
    // remain less than one turn apart even for antipodal relocation.
    const double middle=(source_u+target_u)*.5;
    x=middle+std::remainder(u-middle,1.0);
    const double margin=std::max(.01,(1-std::abs(target_u-source_u))*.45);
    const double a=std::min(source_u,target_u)-margin,b=std::max(source_u,target_u)+margin;
    const double source_w=std::min(base_u,margin*.8);
    const double target_w=std::min(base_u*size*aspect,margin*.8);
    const double mapped=monotone_map(x,{a,target_u-target_w,target_u,target_u+target_w,b},
                                      {a,source_u-source_w,source_u,source_u+source_w,b});
    const double latitude_weight=compact_weight(std::abs(v-source_v),source_h,
                                                 std::min(.48,source_h+d.storm_influence));
    // Near the antipode the shortest corridor changes direction. Expand its
    // support to a full rotation continuously, so both half-turns agree.
    const double delta=std::remainder(d.storm_longitude-source_u,1.0);
    double full=std::clamp((std::abs(delta)-.35)/.15,0.0,1.0);
    full=full*full*(3-2*full);
    return {wrap(x+(mapped-x)*latitude_weight*(1-full)-delta*full),v};
}
} // namespace

Vec2 solar_visual_uv(BodyKind kind, double u, double v, const DesignOverrides& d) {
    u = wrap(u);
    v = std::clamp(v, 0.0, 1.0);
    if (kind != BodyKind::Jupiter && kind != BodyKind::Saturn &&
        kind != BodyKind::Uranus && kind != BodyKind::Neptune) return {u, v};
    if (v == 0.0 || v == 1.0) return {u, v};
    if (kind == BodyKind::Jupiter || kind == BodyKind::Neptune) {
        const double source_u = kind == BodyKind::Jupiter ? 0.37 : 0.19;
        const double source_v = kind == BodyKind::Jupiter ? 0.61 : 0.16;
        if (d.storm_longitude != source_u || d.storm_latitude != source_v ||
            d.storm_aspect != 1.0 || d.storm_scale != 1.0) {
            if (d.storm_influence>0) {
                const auto local=local_storm_uv(u,v,source_u,source_v,d);u=local.x;v=local.y;
            } else {
            const double size = std::max(0.15, d.storm_scale);
            const double angle = pi * std::remainder(u - d.storm_longitude, 1.0);
            u = wrap(source_u + std::atan2(std::sin(angle) / (size * std::sqrt(d.storm_aspect)),
                                           std::cos(angle)) / pi);
            // A monotone rational transform fixes both poles and relocates one storm.
            const double a = source_v * (1.0 - d.storm_latitude);
            const double b = d.storm_latitude * (1.0 - source_v);
            v = a * v / (b + (a - b) * v);
            v = stretch_latitude(v, source_v, std::sqrt(d.storm_aspect) / size);
            }
        }
    }
    if (v <= 0.0) return {u, 0.0};
    if (v >= 1.0) return {u, 1.0};
    if (d.band_warp > 0.0) {
        const double envelope = std::sin(pi * v);
        double flow=std::sin(6*pi*u+9*v)+.35*std::sin(14*pi*u-13*v);
        if (d.storm_influence>0 && (kind==BodyKind::Jupiter || kind==BodyKind::Neptune)) {
            const double su=kind==BodyKind::Jupiter?.37:.19,sv=kind==BodyKind::Jupiter?.61:.16;
            const double anchor=std::sin(6*pi*su+9*sv)+.35*std::sin(14*pi*su-13*sv);
            flow-=anchor*solar_storm_mask(kind,u,v);
        }
        v += d.band_warp * .025 * envelope * envelope * flow;
    }
    return {u, std::clamp(v, 0.0, 1.0)};
}

double solar_storm_mask(BodyKind kind, double u, double v) {
    if (kind != BodyKind::Jupiter && kind != BodyKind::Neptune) return 0.0;
    const bool jupiter = kind == BodyKind::Jupiter;
    const double du = std::remainder(u - (jupiter ? 0.37 : 0.19), 1.0) / (jupiter ? 0.05 : 0.075);
    const double dv = (v - (jupiter ? 0.61 : 0.16)) / (jupiter ? 0.045 : 0.055);
    return std::exp(-0.5 * (du * du + dv * dv));
}

StormInfluenceBounds solar_storm_support(BodyKind kind,const DesignOverrides& d) {
    const double source_u=kind==BodyKind::Jupiter?.37:.19;
    if(std::abs(std::remainder(d.storm_longitude-source_u,1.0))>.35)return {0,1};
    const double source_v=kind==BodyKind::Jupiter?.61:.16;
    const double target_h=std::min(.055*std::max(.15,d.storm_scale)/std::sqrt(d.storm_aspect),
                                  .7*std::min(d.storm_latitude,1-d.storm_latitude));
    const double source_h=std::min(.055,.7*std::min(source_v,1-source_v));
    return {std::max(0.0,std::min(source_v-source_h,d.storm_latitude-target_h)-d.storm_influence),
            std::min(1.0,std::max(source_v+source_h,d.storm_latitude+target_h)+d.storm_influence)};
}

const VisualDetailMap& solar_detail_map(BodyKind kind, SolarShapeLayer layer) {
    static std::array<VisualDetailMap, 20> cache;
    static std::array<std::once_flag, 20> flags;
    const auto index = static_cast<std::size_t>(kind) * 2 +
                       (layer == SolarShapeLayer::VenusRadar ? 1 : 0);
    auto& map = cache.at(index);
    std::call_once(flags.at(index), [&] {
        map.width = 512; map.height = 256;
        std::vector<double> residual(map.width * map.height);
        const auto height_at = [&](double u, double v) {
            return layer == SolarShapeLayer::VenusRadar ? solar_venus_radar_height_sample(u, v)
                                                       : solar_height_sample(kind, u, v);
        };
        for (int y = 0; y < map.height; ++y) {
            for (int x = 0; x < map.width; ++x) {
                const double u = double(x) / map.width, v = double(y) / (map.height - 1);
                double low = 0;
                for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx)
                    low += height_at(u + dx / 96.0, v + dy / 48.0) / 9.0;
                residual[y * map.width + x] = height_at(u, v) - low;
            }
        }
        map.gradient.resize(residual.size());
        for (int y = 0; y < map.height; ++y) for (int x = 0; x < map.width; ++x) {
            map.gradient[y * map.width + x] = {
                (residual[y * map.width + (x + 1) % map.width] -
                 residual[y * map.width + (x + map.width - 1) % map.width]) * map.width * 0.5,
                (residual[std::min(y + 1, map.height - 1) * map.width + x] -
                 residual[std::max(y - 1, 0) * map.width + x]) * (map.height - 1) * 0.5};
        }
    });
    return map;
}

Vec2 sample_visual_detail(const VisualDetailMap& map, double u, double v) {
    const double x = wrap(u) * map.width, y = std::clamp(v, 0.0, 1.0) * (map.height - 1);
    const int x0 = static_cast<int>(x) % map.width, y0 = static_cast<int>(y);
    const int x1 = (x0 + 1) % map.width, y1 = std::min(y0 + 1, map.height - 1);
    const double fx = x - std::floor(x), fy = y - y0;
    const auto a = map.gradient[y0 * map.width + x0], b = map.gradient[y0 * map.width + x1];
    const auto c = map.gradient[y1 * map.width + x0], d = map.gradient[y1 * map.width + x1];
    return {(a.x * (1 - fx) + b.x * fx) * (1 - fy) + (c.x * (1 - fx) + d.x * fx) * fy,
            (a.y * (1 - fx) + b.y * fx) * (1 - fy) + (c.y * (1 - fx) + d.y * fx) * fy};
}

VisualVector perturb_visual_normal(VisualVector normal, VisualVector radial, VisualVector pole,
                                    double longitude_slope, double latitude_slope) {
    const auto cross = [](VisualVector a, VisualVector b) -> VisualVector {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    const auto unit = [](VisualVector p) -> VisualVector {
        const double length = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
        return length > 1e-12 ? VisualVector{p.x / length, p.y / length, p.z / length} : VisualVector{};
    };
    const auto along = unit(cross(radial, pole));
    const auto down = unit(cross(radial, along));
    return unit({normal.x - along.x * longitude_slope - down.x * latitude_slope,
                 normal.y - along.y * longitude_slope - down.y * latitude_slope,
                 normal.z - along.z * longitude_slope - down.z * latitude_slope});
}

bool planet_blocks_light(VisualVector p, VisualVector l, double radius) {
    const double along = p.x * l.x + p.y * l.y + p.z * l.z;
    const double perpendicular = p.x * p.x + p.y * p.y + p.z * p.z - along * along;
    return along < 0.0 && perpendicular < radius * radius;
}

double planet_light_visibility(VisualVector p, VisualVector l, double radius, double footprint) {
    const double along = p.x * l.x + p.y * l.y + p.z * l.z;
    if (along >= 0) return 1;
    const double distance = std::sqrt(std::max(0.0, p.x * p.x + p.y * p.y + p.z * p.z - along * along));
    if (footprint <= 1e-10) return distance < radius ? 0 : 1;
    const double t = std::clamp(.5 + (distance - radius) / footprint, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

double ring_plane_radius(VisualVector p, VisualVector l, VisualVector n) {
    const double denominator = l.x * n.x + l.y * n.y + l.z * n.z;
    if (std::abs(denominator) < 1e-8) return -1.0;
    const double t = -(p.x * n.x + p.y * n.y + p.z * n.z) / denominator;
    if (t <= 1e-6) return -1.0;
    p = {p.x + t * l.x, p.y + t * l.y, p.z + t * l.z};
    return std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
}

} // namespace planet_sandbox
