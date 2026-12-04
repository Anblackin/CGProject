#include "planet_sandbox/studio_ui.h"

#include <cmath>

namespace planet_sandbox {

bool studio_has_comparison_pixels(const RenderFrame& frame) {
    const auto& image = frame.image;
    if (frame.panel_count != 2 || image.width <= 0 || image.width % 2 ||
        image.height <= 0) return false;
    // Validate packed RGB by division before doing any pointer arithmetic.
    const auto stride = image.rgb.size() / image.height;
    return image.rgb.size() % image.height == 0 && stride % 3 == 0 &&
           stride / 3 == static_cast<std::size_t>(image.width);
}

std::vector<StudioDifferencePixel> studio_difference_candidates(const RenderFrame& frame,
                                                               double threshold) {
    if (!studio_has_comparison_pixels(frame)) return {};
    const auto& image = frame.image;
    const auto stride = image.rgb.size() / image.height;
    static const auto linear = [] {
        std::array<double, 256> table{};
        for (std::size_t i = 0; i < table.size(); ++i) table[i] = std::pow(i / 255.0, 2.2);
        return table;
    }();
    const int width = image.width / 2;
    std::array<StudioPixelRegion, 5> regions;
    std::vector<StudioDifferencePixel> hits;
    hits.reserve(regions.size());
    while (hits.size() < regions.size()) {
        StudioDifferencePixel best{-1, -1, 0};
        StudioPixelRegion best_region{};
        for (int y = 0; y < image.height; ++y) {
            const auto* left = image.rgb.data() + y * stride;
            const auto* right = left + stride / 2;
            for (int x = 0; x < width; ++x, left += 3, right += 3) {
                if (left[0] == right[0] && left[1] == right[1] && left[2] == right[2]) continue;
                const double score = (std::abs(linear[left[0]] - linear[right[0]]) +
                                      std::abs(linear[left[1]] - linear[right[1]]) +
                                      std::abs(linear[left[2]] - linear[right[2]])) / 3.0;
                if (score <= best.score || score < threshold) continue;
                const auto region = studio_pixel_region(frame, x, y, 9);
                bool overlaps = false;
                for (std::size_t i = 0; i < hits.size(); ++i) {
                    if (std::abs(regions[i].x - region.x) < region.size &&
                        std::abs(regions[i].y - region.y) < region.size) {
                        overlaps = true;
                        break;
                    }
                }
                if (!overlaps) {
                    best = {x, y, score};
                    best_region = region;
                }
            }
        }
        if (best.x < 0) break;
        regions[hits.size()] = best_region;
        hits.push_back(best);
    }
    return hits;
}

void select_studio_pixel(StudioState& state, int x, int y) {
    auto& diff = state.differences;
    diff.pending = false;
    if (diff.index >= 0 && state.frame_cache.frame) {
        const auto& current = (*diff.candidates)[diff.index];
        const int width = state.frame_cache.frame->image.width / 2;
        if (width <= 0 || x % width != current.x || y != current.y) diff.index = -1;
    }
    state.selected_pixel_x = x;
    state.selected_pixel_y = y;
    state.select_pixel_tab = true;
}

} // namespace planet_sandbox
