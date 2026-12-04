#pragma once
#include "planet_sandbox/renderer.h"
namespace planet_sandbox {
// Reproject only an unchanged physical snapshot. Caller must invalidate on
// geometry/optical edits; analysis and any world-time change bypass history.
std::size_t accumulate_viewing_history(RenderFrame& frame,const RenderConfig& config,double extent,
    const RenderFrame& previous,const RenderConfig& old_config,double old_extent,
    double time,double old_time);
}
