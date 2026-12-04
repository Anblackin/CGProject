#include "planet_sandbox/texture.h"
#include "planet_sandbox/planet_visual.h"
#include "planet_sandbox/solar_system.h"
#include "planet_sandbox/surface_mesh.h"
#include "../src/raster_renderer.cpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <future>
using namespace planet_sandbox;

static void test_minification_preserves_energy_and_alpha() {
    Texture check{64, 64, std::vector<std::uint8_t>(64 * 64 * 4)};
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
        const auto at = (y * 64 + x) * 4;
        for (int c = 0; c < 3; ++c) check.rgba[at + c] = (x + y) % 2 ? 255 : 0;
        check.rgba[at + 3] = 255;
    }
    build_texture_mips(check, true);
    for (double u : {.001, .23, .51, .999}) {
        const auto filtered = sample_texture_filtered(check, u, .21, 4.0);
        assert(std::abs(std::pow(filtered[0], 2.2) - .5) < .008);
        assert(filtered[3] == 1);
        assert(sample_texture_filtered(check, u, .21, 0) == sample_texture(check, u, .21));
    }
    Texture alpha{2, 1, {255, 0, 0, 255, 0, 0, 255, 0}};
    build_texture_mips(alpha, true);
    const auto mixed = sample_texture_filtered(alpha, .5, .5, 1, false);
    assert(mixed[0] > .99 && mixed[2] < .01);
    assert(std::abs(mixed[3] - .5) < .004);
    assert(std::abs(sample_texture_alpha(alpha,.5,.5,1,false)-mixed[3])<1e-12);
    assert(sample_texture_filtered(check, 0, .37, 2) == sample_texture_filtered(check, 1, .37, 2));
}

static void test_planet_shadow_has_pixel_sized_transition() {
    const VisualVector light{0, 0, 1};
    const double center = planet_light_visibility({1, 0, -2}, light, 1, .02);
    assert(center > .45 && center < .55);
    assert(planet_light_visibility({.95, 0, -2}, light, 1, .02) == 0);
    assert(planet_light_visibility({1.05, 0, -2}, light, 1, .02) == 1);
    assert(planet_light_visibility({0, 0, 2}, light, 1, .02) == 1);
}

static void test_shader_filters_minified_solar_assets() {
    Texture stripes{64, 8, std::vector<std::uint8_t>(64 * 8 * 4)};
    for (int y = 0; y < 8; ++y) for (int x = 0; x < 64; ++x) {
        const int i = (y * 64 + x) * 4;
        for (int c = 0; c < 3; ++c) stripes.rgba[i + c] = x % 2 ? 255 : 0;
        stripes.rgba[i + 3] = 255;
    }
    build_texture_mips(stripes, true);
    Appearance a; auto d = baseline_design(BodyKind::Mercury);
    // An emissive fixture isolates filtered texture energy from the rocky BRDF.
    // Mercury's rough surface intentionally has less than unit diffuse gain.
    Material m{a, {}, {}, true}; m.kind = BodyKind::Mercury; m.design = &d;
    m.color_map = &stripes; m.light = {0, 0, 1};
    ShaderFootprint f; f.dx = {.25, 0};
    const auto left = shade_fragment(m, .1, .5, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, false, f);
    const auto right = shade_fragment(m, .11, .5, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, false, f);
    assert(std::abs(left.color.r - .5) < .01);
    assert(std::abs(left.color.r - right.color.r) < .01);
    const auto raw=sample_texture_anisotropic(stripes,.1,.5,f.dx,f.dy);
    assert(std::abs(std::pow(raw[0],2.2)-.5)<.008);
    m.emissive=false;
    const auto lit=shade_fragment(m,.1,.5,{0,0,1},{0,0,1},{0,0,1},false,f);
    const auto response=rock_surface_reflectance({0,0,1},{0,0,1},{0,0,1},d.surface_roughness,0,0);
    const double expected=std::pow(raw[0],2.2)*(.025+.975*response.diffuse)+.92*response.specular;
    assert(std::abs(lit.color.r-expected)<1e-12);
}

static void test_mesh_cache_reuses_geometry_and_invalidates_sculpt() {
    auto d = baseline_design(BodyKind::Earth);
    const auto a = solar_surface_mesh(BodyKind::Earth, d, SolarShapeLayer::Visible, 48);
    d.color_shift = .8; d.surface_detail = 0; d.cloud_shadow = 0;
    const auto b = solar_surface_mesh(BodyKind::Earth, d, SolarShapeLayer::Visible, 48);
    assert(a == b);
    d.sculpt_visible.assign(sculpt_columns * sculpt_rows, .02f);
    const auto c = solar_surface_mesh(BodyKind::Earth, d, SolarShapeLayer::Visible, 48);
    assert(a != c);
    assert(c->vertices[300].position.x != a->vertices[300].position.x);
    const auto small = solar_surface_mesh(BodyKind::Earth, d, SolarShapeLayer::Visible, 12);
    assert(small->vertices.size() < c->vertices.size());
    assert(a->vertices.size() == 49 * 97);
}

static void test_local_storm_moves_one_feature_and_leaves_distant_latitudes() {
    for (auto kind : {BodyKind::Jupiter, BodyKind::Neptune}) {
        auto d=baseline_design(kind);
        const double target=kind==BodyKind::Jupiter?.72:.52;
        d.storm_influence=.1;d.storm_longitude=target;d.storm_latitude=.42;
        const double source_u=kind==BodyKind::Jupiter?.37:.19,source_v=kind==BodyKind::Jupiter?.61:.16;
        const auto at=solar_visual_uv(kind,target,.42,d);
        assert(std::abs(std::remainder(at.x-source_u,1.0))<1e-8 && std::abs(at.y-source_v)<1e-8);
        // Both ends of the latitude corridor are unchanged even after a large move.
        for(double v:{.005,.995}) for(double u:{.01,.3,.8}) {
            const auto far=solar_visual_uv(kind,u,v,d);
            assert(std::abs(std::remainder(far.x-u,1.0))<1e-10 && std::abs(far.y-v)<1e-10);
        }
        d.band_warp=1;
        const auto warped=solar_visual_uv(kind,target,.42,d);
        assert(std::abs(std::remainder(warped.x-source_u,1.0))<1e-8 && std::abs(warped.y-source_v)<1e-8);
        for(int y=1;y<30;++y) for(int x=0;x<40;++x) {
            constexpr double h=1e-6;
            const double u=x/40.0,v=y/30.0;
            const auto a=solar_visual_uv(kind,u-h,v,d),b=solar_visual_uv(kind,u+h,v,d);
            const auto c=solar_visual_uv(kind,u,v-h,d),e=solar_visual_uv(kind,u,v+h,d);
            const double determinant=std::remainder(b.x-a.x,1.0)*(e.y-c.y)-
                                     std::remainder(e.x-c.x,1.0)*(b.y-a.y);
            assert(determinant>0); // The composed local map never folds.
        }
        d.storm_influence=0;
        const auto legacy=solar_visual_uv(kind,.3,.9,d);
        assert(std::abs(std::remainder(legacy.x-.3,1.0))>.01);
    }
}

static void test_local_design_persists_and_legacy_stays_global() {
    auto p=make_solar_system_project();p.bodies[5].design.storm_influence=.23;
    std::ostringstream out;write_project(out,p);
    std::istringstream in(out.str());assert(read_project(in).bodies[5].design.storm_influence==.23);
    auto old=nlohmann::json::parse(out.str());
    for(auto& b:old["bodies"])b["overrides"].erase("storm_influence");
    std::istringstream legacy(old.dump());assert(read_project(legacy).bodies[5].design.storm_influence==0);
    for(double invalid:{-.01,.251,std::numeric_limits<double>::infinity()}) {
        p.bodies[5].design.storm_influence=invalid;bool caught=false;
        try{validate_project(p);}catch(const std::invalid_argument&){caught=true;}
        assert(caught);
    }
    std::vector<std::future<std::shared_ptr<const SurfaceMesh>>> jobs;
    for(int i=0;i<6;++i)jobs.push_back(std::async(std::launch::async,[]{
        return solar_surface_mesh(BodyKind::Mars,baseline_design(BodyKind::Mars),SolarShapeLayer::Visible,24);
    }));
    const auto first=jobs[0].get();for(std::size_t i=1;i<jobs.size();++i)assert(jobs[i].get()==first);
}

static void test_local_storm_legal_extremes_keep_destination_and_orientation() {
    for(auto kind:{BodyKind::Jupiter,BodyKind::Neptune})for(double lat:{.08,.92})
    for(double lon:{0.0,.5,1.0})for(double aspect:{.5,2.0})for(double size:{0.0,3.0}) {
        auto d=baseline_design(kind);d.storm_latitude=lat;d.storm_longitude=lon;
        d.storm_aspect=aspect;d.storm_scale=size;d.band_warp=1;d.storm_influence=.25;
        const auto center=solar_visual_uv(kind,lon,lat,d);
        assert(std::abs(std::remainder(center.x-(kind==BodyKind::Jupiter?.37:.19),1.0))<1e-8);
        assert(std::abs(center.y-(kind==BodyKind::Jupiter?.61:.16))<1e-8);
        for(int x=0;x<12;++x)for(int y=1;y<12;++y) {
            const double u=x/12.0,v=y/12.0,h=1e-7;
            const auto a=solar_visual_uv(kind,u-h,v,d),b=solar_visual_uv(kind,u+h,v,d);
            const auto c=solar_visual_uv(kind,u,v-h,d),e=solar_visual_uv(kind,u,v+h,d);
            const double det=std::remainder(b.x-a.x,1.0)*(e.y-c.y)-std::remainder(e.x-c.x,1.0)*(b.y-a.y);
            assert(std::isfinite(det)&&det>0);
        }
    }
}

static void test_antipodal_drag_and_filtered_seam_are_continuous() {
    auto d=baseline_design(BodyKind::Jupiter);d.storm_latitude=.61;
    d.storm_longitude=.86999;const auto a=solar_visual_uv(BodyKind::Jupiter,.55,.61,d);
    d.storm_longitude=.87001;const auto b=solar_visual_uv(BodyKind::Jupiter,.55,.61,d);
    assert(std::abs(std::remainder(a.x-b.x,1.0))<.001);
    Texture tex{4,1,{255,0,0,255,0,255,0,255,0,0,255,255,128,128,128,255}};
    build_texture_mips(tex,true);
    const auto left=sample_texture_filtered(tex,1-1e-8,.5,1);
    const auto right=sample_texture_filtered(tex,1e-8,.5,1);
    for(int c=0;c<4;++c)assert(std::abs(left[c]-right[c])<1e-5);
}

static void test_off_axis_sphere_keeps_frustum_sliver() {
    Project p;p.view_extent=20*half_fov_tangent/1.35;
    RenderConfig c;c.width=160;c.height=90;
    Rasterizer r(p,c);
    assert(r.visible_sphere({15.84,0,0},1));
    assert(!r.visible_sphere({18,0,0},1));
}

static void test_storm_guide_contains_scaled_support() {
    auto d=baseline_design(BodyKind::Jupiter);d.storm_latitude=.42;
    d.storm_scale=3;d.storm_aspect=.5;d.storm_influence=.1;
    const auto support=solar_storm_support(BodyKind::Jupiter,d);
    assert(std::abs(support.lower_latitude-.0866547622)<1e-6);
    assert(std::abs(support.upper_latitude-.765)<1e-6);
}

int main() {
    test_minification_preserves_energy_and_alpha();
    test_planet_shadow_has_pixel_sized_transition();
    test_shader_filters_minified_solar_assets();
    test_mesh_cache_reuses_geometry_and_invalidates_sculpt();
    test_local_storm_moves_one_feature_and_leaves_distant_latitudes();
    test_local_design_persists_and_legacy_stays_global();
    test_local_storm_legal_extremes_keep_destination_and_orientation();
    test_antipodal_drag_and_filtered_seam_are_continuous();
    test_off_axis_sphere_keeps_frustum_sliver();
    test_storm_guide_contains_scaled_support();
    std::cout << "Filtered textures and shadow visibility passed\n";
}
