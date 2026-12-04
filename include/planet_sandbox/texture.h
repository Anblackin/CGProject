#pragma once

#include "planet_sandbox/project.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace planet_sandbox {

enum class AssetLayer { Color, Height, Clouds, Ring, VenusSurface };
enum class SolarShapeLayer { Visible, VenusRadar };

struct TextureMip {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

struct Texture {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
    std::vector<TextureMip> mips;
};
// Lower-resolution levels exclude the original texture and are immutable after construction.
struct TextureMipmaps { std::vector<Texture> levels; };
TextureMipmaps make_texture_mipmaps(const Texture& texture,bool srgb=true);
std::array<double,4> sample_texture_lod(const Texture& texture,const TextureMipmaps& mipmaps,
                                       double u,double v,double lod,bool wrap_u=true);
const TextureMipmaps& solar_mipmaps(BodyKind kind,AssetLayer layer);

Texture load_texture(const std::string& path);
std::array<double, 4> sample_texture(const Texture& texture, double u, double v,
                                     bool wrap_u = true);
void build_texture_mips(Texture& texture, bool srgb);
std::array<double, 4> sample_texture_filtered(const Texture& texture, double u, double v,
                                              double lod, bool wrap_u = true);
double sample_texture_alpha(const Texture& texture, double u, double v, double lod, bool wrap_u = true);
std::array<double,4> sample_texture_anisotropic(const Texture& texture,double u,double v,Vec2 dx,Vec2 dy);
// Selective samplers retain the RGBA sampler's filtering and validation semantics.
double sample_texture_channel(const Texture& texture,double u,double v,int channel,bool wrap_u=true);
double sample_texture_rgb_mean(const Texture& texture,double u,double v,bool wrap_u=true);
std::string solar_asset_path(BodyKind kind, AssetLayer layer);
const Texture& solar_texture(BodyKind kind, AssetLayer layer);
const Texture& lunar_texture();
double solar_height_sample(BodyKind kind, double u, double v);
double solar_venus_radar_height_sample(double u, double v);
double solar_relief_multiplier(BodyKind kind, double height, double v, double relief);
double solar_shape_multiplier(BodyKind kind, double u, double v,
                              const DesignOverrides& design,
                              SolarShapeLayer layer = SolarShapeLayer::Visible);

} // namespace planet_sandbox
