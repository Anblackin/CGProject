#include "planet_sandbox/studio_theme.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace planet_sandbox {
namespace {
constexpr const char* body_name = "Planet Studio Body";
constexpr const char* heading_name = "Planet Studio Heading";

std::vector<std::string> font_paths() {
#ifdef _WIN32
    const char* windows = std::getenv("WINDIR");
    const auto fonts = std::string(windows ? windows : "C:/Windows") + "/Fonts/";
    return {fonts + "segoeui.ttf", fonts + "arial.ttf"};
#elif defined(__APPLE__)
    return {"/System/Library/Fonts/Supplemental/Arial.ttf", "/Library/Fonts/Arial.ttf"};
#else
    return {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
            "/usr/share/fonts/TTF/DejaVuSans.ttf"};
#endif
}

ImFont* find_font(const char* name) {
    if (!ImGui::GetCurrentContext()) return nullptr;
    for (auto* font : ImGui::GetIO().Fonts->Fonts)
        if (std::strcmp(font->GetDebugName(), name) == 0) return font;
    return nullptr;
}

ImFont* add_font(ImFontAtlas& atlas, const char* name, float size) {
    ImFontConfig config;
    config.SizePixels = size;
    config.OversampleH = 2;
    config.OversampleV = 1;
    std::snprintf(config.Name, sizeof(config.Name), "%s", name);
    for (const auto& path : font_paths()) {
        auto* probe = std::fopen(path.c_str(), "rb");
        if (!probe) continue;
        std::fclose(probe);
        if (auto* font = atlas.AddFontFromFileTTF(path.c_str(), size, &config,
                                                atlas.GetGlyphRangesDefault())) return font;
    }
    return atlas.AddFontDefault(&config);
}

void configure_fonts(float scale) {
    auto& io = ImGui::GetIO();
    auto& atlas = *io.Fonts;
    auto* body = find_font(body_name);
    if (!body) {
        atlas.TexDesiredWidth = 1024;
        body = add_font(atlas, body_name, 16 * scale);
    }
    // Derive the heading size from the existing body so later DPI changes keep
    // their ratio while reusing the same two atlas entries.
    if (!find_font(heading_name)) add_font(atlas, heading_name, body->FontSize > 0
        ? body->FontSize * 1.5f : 24 * scale);
    if (!atlas.IsBuilt()) atlas.Build();
    io.FontDefault = body;
    io.FontGlobalScale = 16 * scale / body->FontSize;
}
} // namespace

void configure_studio_theme(float scale) {
    if (!ImGui::GetCurrentContext()) return;
    scale = std::isfinite(scale) ? std::max(1.0f, std::min(scale, 2.0f)) : 1.0f;
    auto& style = ImGui::GetStyle();
    style = ImGuiStyle();
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = ImVec2(16, 16);
    style.FramePadding = ImVec2(12, 8);
    style.ItemSpacing = ImVec2(10, 8);
    style.ItemInnerSpacing = ImVec2(6, 6);
    style.CellPadding = ImVec2(10, 8);
    style.IndentSpacing = 20;
    style.ScrollbarSize = 6;
    style.GrabMinSize = 10;
    style.WindowRounding = 2;
    style.ChildRounding = 2;
    style.FrameRounding = 2;
    style.PopupRounding = 2;
    style.ScrollbarRounding = 2;
    style.GrabRounding = 2;
    style.TabRounding = 0;
    style.WindowBorderSize = 1;
    style.ChildBorderSize = 1;
    style.PopupBorderSize = 1;
    style.FrameBorderSize = 0;
    style.TabBorderSize = 0;
    style.WindowTitleAlign = ImVec2(0, 0.5f);

    const ImVec4 text(0.94f, 0.94f, 0.94f, 1);
    const ImVec4 muted(0.58f, 0.58f, 0.58f, 1);
    const ImVec4 card(0.055f, 0.055f, 0.055f, 0.90f);
    const ImVec4 border(0.32f, 0.32f, 0.32f, 0.35f);
    const ImVec4 hover(0.20f, 0.20f, 0.20f, 0.62f);
    const ImVec4 active(0.29f, 0.29f, 0.29f, 0.65f);
    const ImVec4 cyan(0.20f, 0.72f, 0.86f, 1);
    auto* color = style.Colors;
    color[ImGuiCol_Text] = text;
    color[ImGuiCol_TextDisabled] = muted;
    color[ImGuiCol_WindowBg] = card;
    color[ImGuiCol_ChildBg] = card;
    color[ImGuiCol_PopupBg] = ImVec4(0.07f, 0.07f, 0.07f, 0.97f);
    color[ImGuiCol_Border] = border;
    color[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    color[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.12f, 0.12f, 0.75f);
    color[ImGuiCol_FrameBgHovered] = hover;
    color[ImGuiCol_FrameBgActive] = active;
    color[ImGuiCol_TitleBg] = card;
    color[ImGuiCol_TitleBgActive] = card;
    color[ImGuiCol_TitleBgCollapsed] = card;
    color[ImGuiCol_MenuBarBg] = card;
    color[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0.15f);
    color[ImGuiCol_ScrollbarGrab] = ImVec4(0.40f, 0.40f, 0.40f, 0.65f);
    color[ImGuiCol_ScrollbarGrabHovered] = muted;
    color[ImGuiCol_ScrollbarGrabActive] = text;
    color[ImGuiCol_CheckMark] = cyan;
    color[ImGuiCol_SliderGrab] = muted;
    color[ImGuiCol_SliderGrabActive] = cyan;
    color[ImGuiCol_Button] = ImVec4(0, 0, 0, 0);
    color[ImGuiCol_ButtonHovered] = hover;
    color[ImGuiCol_ButtonActive] = active;
    color[ImGuiCol_Header] = ImVec4(0.20f, 0.20f, 0.20f, 0.35f);
    color[ImGuiCol_HeaderHovered] = hover;
    color[ImGuiCol_HeaderActive] = active;
    color[ImGuiCol_Separator] = border;
    color[ImGuiCol_SeparatorHovered] = muted;
    color[ImGuiCol_SeparatorActive] = cyan;
    color[ImGuiCol_ResizeGrip] = ImVec4(1, 1, 1, 0.10f);
    color[ImGuiCol_ResizeGripHovered] = hover;
    color[ImGuiCol_ResizeGripActive] = active;
    color[ImGuiCol_Tab] = ImVec4(0, 0, 0, 0);
    color[ImGuiCol_TabHovered] = hover;
    color[ImGuiCol_TabSelected] = active;
    color[ImGuiCol_TabSelectedOverline] = cyan;
    color[ImGuiCol_TabDimmed] = card;
    color[ImGuiCol_TabDimmedSelected] = hover;
    color[ImGuiCol_TabDimmedSelectedOverline] = muted;
    color[ImGuiCol_PlotLines] = cyan;
    color[ImGuiCol_PlotLinesHovered] = text;
    color[ImGuiCol_PlotHistogram] = muted;
    color[ImGuiCol_PlotHistogramHovered] = cyan;
    color[ImGuiCol_TableHeaderBg] = hover;
    color[ImGuiCol_TableBorderStrong] = border;
    color[ImGuiCol_TableBorderLight] = ImVec4(1, 1, 1, 0.08f);
    color[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    color[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
    color[ImGuiCol_TextSelectedBg] = ImVec4(0.20f, 0.72f, 0.86f, 0.25f);
    color[ImGuiCol_TextLink] = cyan;
    color[ImGuiCol_DragDropTarget] = cyan;
    color[ImGuiCol_NavCursor] = cyan;
    color[ImGuiCol_NavWindowingHighlight] = text;
    color[ImGuiCol_NavWindowingDimBg] = ImVec4(0, 0, 0, 0.55f);
    color[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.65f);
    style.ScaleAllSizes(scale);
    configure_fonts(scale);
}

ImFont* studio_heading_font() { return find_font(heading_name); }
} // namespace planet_sandbox
