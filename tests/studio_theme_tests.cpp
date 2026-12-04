#include "planet_sandbox/studio_theme.h"
#include <imgui.h>
#ifdef NDEBUG
#error Studio theme tests require enabled assertions
#endif
#include <cassert>
#include <cmath>
#include <limits>
using namespace planet_sandbox;

static void test_body_and_heading_have_distinct_readable_sizes() {
    ImGui::CreateContext();
    configure_studio_theme();
    auto& io = ImGui::GetIO();
    auto* heading = studio_heading_font();
    assert(io.FontDefault && heading);
    assert(heading != io.FontDefault && "Headings need their own larger font");
    assert(std::abs(io.FontDefault->FontSize * io.FontGlobalScale - 16.0f) < 0.01f);
    assert(std::abs(heading->FontSize * io.FontGlobalScale - 24.0f) < 0.01f);
    assert(io.Fonts->Build());
    assert(io.FontDefault->FindGlyphNoFallback('A'));
    assert(heading->FindGlyphNoFallback('A'));
    assert(io.Fonts->TexWidth <= 2048 && io.Fonts->TexHeight <= 2048);
    assert(io.FontDefault->FontSize + ImGui::GetStyle().FramePadding.y * 2 >= 32);
    ImGui::DestroyContext();
}

static void test_scene_cards_remain_neutral_and_see_through() {
    ImGui::CreateContext();
    configure_studio_theme();
    const auto& style = ImGui::GetStyle();
    const auto& card = style.Colors[ImGuiCol_ChildBg];
    assert(card.x < 0.09f && card.y < 0.09f && card.z < 0.09f);
    assert(std::abs(card.x - card.z) < 0.015f);
    assert(card.w > 0.6f && card.w < 1.0f);
    assert(style.Colors[ImGuiCol_Text].x > 0.85f);
    assert(style.Colors[ImGuiCol_Button].w == 0);
    const auto& hover = style.Colors[ImGuiCol_ButtonHovered];
    assert(std::abs(hover.x - hover.z) < 0.015f);
    assert(style.WindowRounding <= 2 && style.FrameRounding <= 2);
    assert(style.ScrollbarSize <= 8);
    ImGui::DestroyContext();
}

static void test_reconfiguration_reuses_fonts_without_accumulating_scale() {
    ImGui::CreateContext();
    configure_studio_theme();
    auto& io = ImGui::GetIO();
    auto* body = io.FontDefault;
    auto* heading = studio_heading_font();
    const auto count = io.Fonts->Fonts.Size;
    const auto padding = ImGui::GetStyle().FramePadding.y;
    assert(count == 2);
    configure_studio_theme();
    assert(io.Fonts->Fonts.Size == count && io.FontDefault == body);
    assert(studio_heading_font() == heading);
    assert(ImGui::GetStyle().FramePadding.y == padding);
    configure_studio_theme(2);
    assert(io.Fonts->Fonts.Size == count && io.FontDefault == body);
    assert(studio_heading_font() == heading);
    assert(std::abs(body->FontSize * io.FontGlobalScale - 32) < 0.01f);
    assert(std::abs(heading->FontSize * io.FontGlobalScale - 48) < 0.01f);
    assert(ImGui::GetStyle().FramePadding.y == padding * 2);
    configure_studio_theme();
    assert(ImGui::GetStyle().FramePadding.y == padding);
    assert(std::abs(body->FontSize * io.FontGlobalScale - 16) < 0.01f);
    ImGui::DestroyContext();
}

static void test_initial_dpi_font_atlas_is_bounded_and_context_local() {
    assert(!studio_heading_font());
    auto* configured = ImGui::CreateContext();
    configure_studio_theme(2);
    auto& io = ImGui::GetIO();
    assert(io.Fonts->Build());
    assert(io.Fonts->TexWidth <= 2048 && io.Fonts->TexHeight <= 2048);
    assert(std::abs(io.FontDefault->FontSize * io.FontGlobalScale - 32) < 0.01f);
    assert(std::abs(studio_heading_font()->FontSize * io.FontGlobalScale - 48) < 0.01f);
    auto* heading = studio_heading_font();
    auto* unconfigured = ImGui::CreateContext();
    ImGui::SetCurrentContext(unconfigured);
    assert(!studio_heading_font());
    ImGui::SetCurrentContext(configured);
    assert(studio_heading_font() == heading);
    configure_studio_theme(std::numeric_limits<float>::quiet_NaN());
    assert(std::abs(io.FontDefault->FontSize * io.FontGlobalScale - 16) < 0.01f);
    ImGui::DestroyContext(unconfigured);
    ImGui::DestroyContext(configured);
}

int main() {
    test_body_and_heading_have_distinct_readable_sizes();
    test_scene_cards_remain_neutral_and_see_through();
    test_reconfiguration_reuses_fonts_without_accumulating_scale();
    test_initial_dpi_font_atlas_is_bounded_and_context_local();
}
