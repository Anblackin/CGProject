#pragma once
#include "planet_sandbox/planet_visual.h"
#include <memory>

namespace planet_sandbox {
struct SurfaceVertex { VisualVector position, normal; double u, v; };
struct SurfaceMesh { int rows = 0, columns = 0; std::vector<SurfaceVertex> vertices; };

// One immutable entry per body/layer/resolution; callers may retain older snapshots.
std::shared_ptr<const SurfaceMesh> solar_surface_mesh(BodyKind kind, const DesignOverrides& design,
                                                       SolarShapeLayer layer, int rows);
} // namespace planet_sandbox
