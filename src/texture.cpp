#include "planet_sandbox/texture.h"
#include "planet_sandbox/solar_system.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace planet_sandbox {
namespace {

Texture artistic_shape_map(BodyKind kind, AssetLayer layer) {
    const Texture& color = solar_texture(kind, layer);
    constexpr int width = 256;
    constexpr int height = 128;
    if (color.width < width || color.height < height ||
        color.width % width != 0 || color.height % height != 0) {
        throw std::runtime_error("Unsupported color map dimensions for artistic shape");
    }
    std::vector<double> luminance(static_cast<std::size_t>(width) * height);
    const int block_x = color.width / width;
    const int block_y = color.height / height;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            double sum = 0.0;
            for (int dy = 0; dy < block_y; ++dy) {
                for (int dx = 0; dx < block_x; ++dx) {
                    const std::size_t source =
                        (static_cast<std::size_t>(y * block_y + dy) * color.width +
                         x * block_x + dx) * 4;
                    sum += (0.2126 * color.rgba[source] +
                            0.7152 * color.rgba[source + 1] +
                            0.0722 * color.rgba[source + 2]) / 255.0;
                }
            }
            luminance[static_cast<std::size_t>(y) * width + x] = sum / (block_x * block_y);
        }
    }
    std::vector<double> smoothed(luminance.size());
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            double sum = 0.0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int source_x = (x + dx + width) % width;
                    const int source_y = std::clamp(y + dy, 0, height - 1);
                    sum += luminance[static_cast<std::size_t>(source_y) * width + source_x];
                }
            }
            smoothed[static_cast<std::size_t>(y) * width + x] = sum / 9.0;
        }
    }
    const double mean = std::accumulate(smoothed.begin(), smoothed.end(), 0.0) / smoothed.size();
    double variance = 0.0;
    for (double value : smoothed) variance += (value - mean) * (value - mean);
    const double spread = std::max(0.01, std::sqrt(variance / smoothed.size()));
    Texture shape{width, height, std::vector<std::uint8_t>(smoothed.size() * 4)};
    for (std::size_t pixel = 0; pixel < smoothed.size(); ++pixel) {
        const double relative = std::clamp(0.5 + (smoothed[pixel] - mean) / (4.0 * spread),
                                           0.0, 1.0);
        const auto value = static_cast<std::uint8_t>(std::round(relative * 255.0));
        for (int channel = 0; channel < 3; ++channel) shape.rgba[pixel * 4 + channel] = value;
        shape.rgba[pixel * 4 + 3] = 255;
    }
    return shape;
}

const Texture& solar_shape_map(BodyKind kind, AssetLayer layer) {
    static std::mutex mutex;
    static std::map<std::pair<BodyKind, AssetLayer>, Texture> cache;
    std::lock_guard<std::mutex> lock(mutex);
    const auto key = std::make_pair(kind, layer);
    auto found = cache.find(key);
    if (found == cache.end()) found = cache.emplace(key, artistic_shape_map(kind, layer)).first;
    return found->second;
}

} // namespace

Texture load_texture(const std::string& path) {
    int width = 0, height = 0, channels = 0;
    stbi_uc* decoded = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (!decoded) throw std::runtime_error("Could not load texture: " + path);
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
        stbi_image_free(decoded);
        throw std::runtime_error("Unsupported texture dimensions: " + path);
    }
    const std::size_t bytes = static_cast<std::size_t>(width) * height * 4;
    Texture texture{width, height, std::vector<std::uint8_t>(decoded, decoded + bytes)};
    stbi_image_free(decoded);
    return texture;
}

namespace {
struct TextureFootprint {
    std::array<std::size_t,4> offsets;
    double fx,fy;
};
template<class Pixels>
TextureFootprint texture_footprint(const Pixels& texture,double u,double v,bool wrap_u,bool periodic=false) {
    if (texture.width <= 0 || texture.height <= 0 ||
        texture.rgba.size() != static_cast<std::size_t>(texture.width) * texture.height * 4 ||
        !std::isfinite(u) || !std::isfinite(v)) {
        throw std::invalid_argument("Invalid texture or UV coordinate");
    }
    u = wrap_u ? u - std::floor(u) : std::clamp(u, 0.0, 1.0);
    v = std::clamp(v, 0.0, 1.0);
    const double x = periodic && wrap_u ? u * texture.width - .5 : u * (texture.width - 1);
    const double y = v * (texture.height - 1);
    const int left=static_cast<int>(std::floor(x));
    const int x0 = periodic && wrap_u ? (left%texture.width+texture.width)%texture.width : left;
    const int y0 = static_cast<int>(y);
    const int x1 = wrap_u ? (x0 + 1) % texture.width : std::min(x0 + 1, texture.width - 1);
    const int y1 = std::min(y0 + 1, texture.height - 1);
    const double fx = x - std::floor(x), fy = y - y0;
    const auto offset=[&](int px,int py){return (static_cast<std::size_t>(py)*texture.width+px)*4;};
    return {{{offset(x0,y0),offset(x1,y0),offset(x0,y1),offset(x1,y1)}},fx,fy};
}
template<class Pixels>
double interpolate_channel(const Pixels& texture,const TextureFootprint& sample,int channel) {
    const auto at=[&](int corner){return texture.rgba[sample.offsets[corner]+channel]/255.0;};
    return (at(0)*(1.0-sample.fx)+at(1)*sample.fx)*(1.0-sample.fy)+
           (at(2)*(1.0-sample.fx)+at(3)*sample.fx)*sample.fy;
}
} // namespace

template<class Pixels>
std::array<double,4> bilinear(const Pixels& texture,double u,double v,bool wrap_u,bool periodic=false) {
    const auto sample=texture_footprint(texture,u,v,wrap_u,periodic);
    std::array<double,4> color{};
    for(int channel=0;channel<4;++channel) color[channel]=interpolate_channel(texture,sample,channel);
    return color;
}

std::array<double, 4> sample_texture(const Texture& texture, double u, double v, bool wrap_u) {
    return bilinear(texture, u, v, wrap_u);
}

void build_texture_mips(Texture& texture, bool srgb) {
    if (texture.width <= 0 || texture.height <= 0 ||
        texture.rgba.size() != std::size_t(texture.width) * texture.height * 4)
        throw std::invalid_argument("Invalid texture for mip generation");
    texture.mips.clear();
    static const auto decode=[] {
        std::array<double,256> values{};
        for(int i=0;i<256;++i)values[i]=std::pow(i/255.0,2.2);
        return values;
    }();
    int width = texture.width, height = texture.height;
    const auto* pixels = &texture.rgba;
    while (width > 1 || height > 1) {
        TextureMip next{(width + 1) / 2, (height + 1) / 2, {}};
        next.rgba.resize(std::size_t(next.width) * next.height * 4);
        for (int y = 0; y < next.height; ++y) for (int x = 0; x < next.width; ++x) {
            double alpha = 0, count = 0; std::array<double, 3> color{};
            for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) {
                const int sx = 2 * x + dx, sy = 2 * y + dy;
                if (sx >= width || sy >= height) continue;
                const auto at = (std::size_t(sy) * width + sx) * 4;
                const double a = (*pixels)[at + 3] / 255.0;
                alpha += a; ++count;
                for (int c = 0; c < 3; ++c) {
                    const double value = (*pixels)[at + c] / 255.0;
                    color[c] += (srgb ? decode[(*pixels)[at+c]] : value) * a;
                }
            }
            const auto at = (std::size_t(y) * next.width + x) * 4;
            for (int c = 0; c < 3; ++c) {
                double value = alpha > 0 ? color[c] / alpha : 0;
                if (srgb) value = std::pow(value, 1 / 2.2);
                next.rgba[at + c] = std::uint8_t(std::round(std::clamp(value, 0.0, 1.0) * 255));
            }
            next.rgba[at + 3] = std::uint8_t(std::round(alpha / count * 255));
        }
        texture.mips.push_back(std::move(next));
        width = texture.mips.back().width; height = texture.mips.back().height;
        pixels = &texture.mips.back().rgba;
    }
}

std::array<double, 4> sample_texture_filtered(const Texture& texture, double u, double v,
                                              double lod, bool wrap_u) {
    if (!std::isfinite(lod)) throw std::invalid_argument("Invalid texture footprint");
    if (lod <= 0 || texture.mips.empty()) return sample_texture(texture, u, v, wrap_u);
    lod = std::min(lod, double(texture.mips.size()));
    const int low = int(lod), high = std::min(low + 1, int(texture.mips.size()));
    const auto at = [&](int level) {
        return level ? bilinear(texture.mips[level-1],u,v,wrap_u,true) : bilinear(texture,u,v,wrap_u,true);
    };
    auto a = at(low); const auto b = at(high);
    for (int c = 0; c < 4; ++c) a[c] += (b[c] - a[c]) * (lod - low);
    return a;
}

double sample_texture_alpha(const Texture& texture, double u, double v, double lod, bool wrap_u) {
    if (!std::isfinite(lod) || !std::isfinite(u) || !std::isfinite(v) || texture.width<=0 || texture.height<=0 ||
        texture.rgba.size()!=std::size_t(texture.width)*texture.height*4)
        throw std::invalid_argument("Invalid alpha texture sample");
    const auto sample=[&](const auto& level) {
        double x=wrap_u?(u-std::floor(u))*level.width-.5:std::clamp(u,0.0,1.0)*(level.width-1);
        double y=std::clamp(v,0.0,1.0)*(level.height-1);
        const int left=int(std::floor(x)),a=wrap_u?(left%level.width+level.width)%level.width:left;
        const int b=int(y),c=wrap_u?(a+1)%level.width:std::min(a+1,level.width-1),d=std::min(b+1,level.height-1);
        const double fx=x-std::floor(x),fy=y-b;
        const auto at=[&](int i,int j){return level.rgba[(std::size_t(j)*level.width+i)*4+3]/255.0;};
        return (at(a,b)*(1-fx)+at(c,b)*fx)*(1-fy)+(at(a,d)*(1-fx)+at(c,d)*fx)*fy;
    };
    lod=std::clamp(lod,0.0,double(texture.mips.size()));
    const int low=int(lod),high=std::min(low+1,int(texture.mips.size()));
    const auto at=[&](int i){return i?sample(texture.mips[i-1]):sample(texture);};
    const double a=at(low);return high==low?a:a+(at(high)-a)*(lod-low);
}

std::array<double,4> sample_texture_anisotropic(const Texture& texture,double u,double v,Vec2 dx,Vec2 dy) {
    const double a=std::hypot(dx.x*texture.width,dx.y*texture.height),b=std::hypot(dy.x*texture.width,dy.y*texture.height);
    const Vec2 major=a>=b?dx:dy;
    const double high=std::max(a,b),low=std::max(1.0,std::min(a,b));
    const int taps=std::clamp(int(std::ceil(high/low)),1,4);
    const double lod=std::log2(std::max(low,high/taps));
    std::array<double,4> result{};
    for(int i=0;i<taps;++i) {
        const double t=(i+.5)/taps-.5;
        const auto sample=sample_texture_filtered(texture,u+major.x*t,v+major.y*t,lod);
        for(int c=0;c<4;++c)result[c]+=sample[c]/taps;
    }
    return result;
}

double sample_texture_channel(const Texture& texture,double u,double v,int channel,bool wrap_u) {
    if(channel<0 || channel>3) throw std::invalid_argument("Invalid texture channel");
    return interpolate_channel(texture,texture_footprint(texture,u,v,wrap_u),channel);
}

double sample_texture_rgb_mean(const Texture& texture,double u,double v,bool wrap_u) {
    const auto sample=texture_footprint(texture,u,v,wrap_u);
    bool gray=true;
    for(auto offset:sample.offsets) {
        if(texture.rgba[offset]!=texture.rgba[offset+1] || texture.rgba[offset]!=texture.rgba[offset+2]) {
            gray=false;break;
        }
    }
    const double red=interpolate_channel(texture,sample,0);
    if(gray) return (red+red+red)/3;
    return (red+interpolate_channel(texture,sample,1)+interpolate_channel(texture,sample,2))/3;
}

TextureMipmaps make_texture_mipmaps(const Texture& texture,bool srgb) {
    sample_texture(texture,0,0);
    TextureMipmaps result;
    const Texture* previous=&texture;
    while(previous->width>1 || previous->height>1) {
        const int width=std::max(1,previous->width/2),height=std::max(1,previous->height/2);
        Texture next{width,height,std::vector<std::uint8_t>(static_cast<std::size_t>(width)*height*4)};
        for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
            const int x0=x*previous->width/width,x1=(x+1)*previous->width/width;
            const int y0=y*previous->height/height,y1=(y+1)*previous->height/height;
            for(int c=0;c<4;++c) {
                double sum=0;
                for(int py=y0;py<y1;++py) for(int px=x0;px<x1;++px) {
                    const double value=previous->rgba[(static_cast<std::size_t>(py)*previous->width+px)*4+c]/255.0;
                    sum+=srgb && c<3?std::pow(value,2.2):value;
                }
                double average=sum/((x1-x0)*(y1-y0));
                if(srgb && c<3) average=std::pow(average,1/2.2);
                next.rgba[(static_cast<std::size_t>(y)*width+x)*4+c]=static_cast<std::uint8_t>(std::round(average*255));
            }
        }
        result.levels.push_back(std::move(next));previous=&result.levels.back();
    }
    return result;
}

std::array<double,4> sample_texture_lod(const Texture& texture,const TextureMipmaps& mipmaps,
                                      double u,double v,double lod,bool wrap_u) {
    if(!std::isfinite(lod)) throw std::invalid_argument("Invalid texture LOD");
    lod=std::clamp(lod,0.0,double(mipmaps.levels.size()));
    const int low=static_cast<int>(lod),high=std::min(low+1,int(mipmaps.levels.size()));
    const auto level=[&](int index)->const Texture& {return index==0?texture:mipmaps.levels[index-1];};
    auto result=sample_texture(level(low),u,v,wrap_u);
    if(high==low || lod==low) return result;
    const auto next=sample_texture(level(high),u,v,wrap_u);
    for(int c=0;c<4;++c) result[c]+= (next[c]-result[c])*(lod-low);
    return result;
}

const TextureMipmaps& solar_mipmaps(BodyKind kind,AssetLayer layer) {
    static std::mutex mutex;
    static std::map<std::pair<BodyKind,AssetLayer>,TextureMipmaps> cache;
    std::lock_guard<std::mutex> lock(mutex);
    const auto key=std::make_pair(kind,layer);
    auto found=cache.find(key);
    if(found==cache.end()) found=cache.emplace(key,make_texture_mipmaps(solar_texture(kind,layer),layer!=AssetLayer::Clouds)).first;
    return found->second;
}

std::string solar_asset_path(BodyKind kind, AssetLayer layer) {
    std::string name;
    switch (layer) {
    case AssetLayer::Color: name = body_kind_id(kind) + std::string(".jpg"); break;
    case AssetLayer::Height:
        if (kind != BodyKind::Earth && kind != BodyKind::Mars) break;
        name = body_kind_id(kind) + std::string("_height.jpg");
        break;
    case AssetLayer::Clouds:
        if (kind == BodyKind::Earth) name = "earth_clouds.jpg";
        break;
    case AssetLayer::Ring:
        if (kind == BodyKind::Saturn) name = "saturn_ring_alpha.png";
        break;
    case AssetLayer::VenusSurface:
        if (kind == BodyKind::Venus) name = "venus_surface.jpg";
        break;
    }
    if (name.empty() || kind == BodyKind::Custom) {
        throw std::invalid_argument("No baseline texture for this body and layer");
    }
    return std::string(PLANET_ASSET_DIR) + "/" + name;
}

const Texture& lunar_texture() {
    static const Texture texture=[] {
        auto map=load_texture(std::string(PLANET_ASSET_DIR)+"/moon.jpg");
        build_texture_mips(map,true);
        return map;
    }();
    return texture;
}

const Texture& solar_texture(BodyKind kind, AssetLayer layer) {
    static std::mutex mutex;
    static std::map<std::pair<BodyKind, AssetLayer>, Texture> cache;
    std::lock_guard<std::mutex> lock(mutex);
    const auto key = std::make_pair(kind, layer);
    auto found = cache.find(key);
    if (found == cache.end()) {
        found = cache.emplace(key, load_texture(solar_asset_path(kind, layer))).first;
        build_texture_mips(found->second, layer != AssetLayer::Clouds && layer != AssetLayer::Height);
    }
    return found->second;
}

double solar_height_sample(BodyKind kind, double u, double v) {
    if (kind == BodyKind::Earth || kind == BodyKind::Mars) {
        const double aligned_u = kind == BodyKind::Mars ? u + 0.5 : u;
        return sample_texture(solar_texture(kind, AssetLayer::Height), aligned_u, v)[0];
    }
    return sample_texture(solar_shape_map(kind, AssetLayer::Color), u, v)[0];
}

double solar_venus_radar_height_sample(double u, double v) {
    return sample_texture(solar_shape_map(BodyKind::Venus, AssetLayer::VenusSurface), u, v)[0];
}

double solar_relief_multiplier(BodyKind kind, double height, double v, double relief) {
    if (v <= 0.0 || v >= 1.0 || relief == 0.0) return 1.0;
    const double latitude_factor = std::clamp(std::sin(3.14159265358979323846 * v) / 0.2,
                                               0.0, 1.0);
    const double polar_fade = latitude_factor * latitude_factor * (3.0 - 2.0 * latitude_factor);
    if (kind == BodyKind::Earth) {
        return 1.0 + std::max(0.0, height - 0.04) * 0.012 * relief * polar_fade;
    }
    if (kind == BodyKind::Mars) {
        return 1.0 + (height - 0.5) * 0.045 * relief * polar_fade;
    }
    double amplitude = 0.0;
    switch (kind) {
    case BodyKind::Sun: amplitude = 0.024; break;
    case BodyKind::Mercury: amplitude = 0.052; break;
    case BodyKind::Venus: amplitude = 0.028; break;
    case BodyKind::Jupiter: amplitude = 0.018; break;
    case BodyKind::Saturn: amplitude = 0.026; break;
    case BodyKind::Uranus: amplitude = 0.022; break;
    case BodyKind::Neptune: amplitude = 0.030; break;
    default: throw std::invalid_argument("No relative shape for this body");
    }
    return 1.0 + (height - 0.5) * amplitude * relief * polar_fade;
}

} // namespace planet_sandbox
