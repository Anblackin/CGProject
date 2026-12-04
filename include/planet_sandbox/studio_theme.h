#pragma once

struct ImFont;

namespace planet_sandbox {

// Configure the current ImGui context before the renderer creates its font texture.
// Repeated calls reuse the context's fonts and apply scale without accumulation.
void configure_studio_theme(float scale = 1.0f);
ImFont* studio_heading_font();

} // namespace planet_sandbox
