#include "planet_sandbox/surface_mesh.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <stdexcept>

namespace planet_sandbox {
namespace {
constexpr double pi = 3.14159265358979323846;
VisualVector subtract(VisualVector a, VisualVector b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
VisualVector normal(VisualVector a, VisualVector b) {
    VisualVector n{a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
    const double length = std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
    return length > 0 ? VisualVector{n.x/length,n.y/length,n.z/length} : VisualVector{0,1,0};
}
struct Key {
    std::array<double, 11> values;
    std::vector<float> visible, radar;
    bool operator==(const Key& b) const { return values==b.values && visible==b.visible && radar==b.radar; }
};
Key geometry_key(const DesignOverrides& d, SolarShapeLayer layer) {
    return {{d.relief,d.crater_depth,d.radar_relief,d.belt_relief,d.storm_relief,d.storm_scale,
             d.storm_longitude,d.storm_latitude,d.storm_aspect,d.band_warp,d.storm_influence},
            d.sculpt_visible, layer==SolarShapeLayer::VenusRadar ? d.sculpt_radar : std::vector<float>{}};
}
struct Entry { Key key{}; std::shared_ptr<const SurfaceMesh> mesh; };
} // namespace

std::shared_ptr<const SurfaceMesh> solar_surface_mesh(BodyKind kind, const DesignOverrides& design,
                                                       SolarShapeLayer layer, int rows) {
    const int level = rows==12 ? 0 : rows==24 ? 1 : rows==48 ? 2 : -1;
    if (level<0 || kind==BodyKind::Custom) throw std::invalid_argument("Unsupported solar mesh");
    const std::size_t slot = std::size_t(kind)*6 + (layer==SolarShapeLayer::VenusRadar ? 3 : 0) + level;
    static std::array<Entry,60> entries;
    static std::mutex mutex;
    const auto key = geometry_key(design, layer);
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (entries.at(slot).mesh && entries[slot].key==key) return entries[slot].mesh;
    }
    auto mesh = std::make_shared<SurfaceMesh>(); mesh->rows=rows; mesh->columns=rows*2;
    const int columns=mesh->columns;
    mesh->vertices.resize((rows+1)*(columns+1));
    for(int y=0;y<=rows;++y) for(int x=0;x<=columns;++x) {
        const double u=double(x)/columns,v=double(y)/rows,theta=pi*v,phi=2*pi*u;
        const VisualVector radial{std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi)};
        const double r=solar_shape_multiplier(kind,u,v,design,layer);
        mesh->vertices[y*(columns+1)+x]={{radial.x*r,radial.y*r,radial.z*r},radial,u,v};
    }
    for(int y=1;y<rows;++y) for(int x=0;x<=columns;++x) {
        const int left=x==0?columns-1:x-1,right=x==columns?1:x+1;
        mesh->vertices[y*(columns+1)+x].normal=normal(
            subtract(mesh->vertices[y*(columns+1)+right].position,mesh->vertices[y*(columns+1)+left].position),
            subtract(mesh->vertices[(y+1)*(columns+1)+x].position,mesh->vertices[(y-1)*(columns+1)+x].position));
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        if(entries[slot].mesh && entries[slot].key==key) return entries[slot].mesh;
        entries[slot]={key,mesh};
    }
    return mesh;
}
} // namespace planet_sandbox
