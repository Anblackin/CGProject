#pragma once
#include <imgui_internal.h>
#include <cassert>
#include <cstring>

// Match the child itself, rather than another child's parent path.
inline ImGuiWindow* studio_test_window(const char* child) {
    for (auto* window : GImGui->Windows) {
        const char* leaf = std::strrchr(window->Name, '/');
        if (leaf && std::strncmp(leaf + 1, child, std::strlen(child)) == 0 && window->Active)
            return window;
    }
    return nullptr;
}

// Ask ImGui for the submitted widget's navigation rectangle, then send real
// mouse input to it. This keeps gesture tests independent of panel positions.
template<class Draw>
ImRect studio_test_item_rect(Draw draw, ImGuiWindow* window, ImGuiID id) {
    assert(window);
    ImGui::FocusWindow(window);
    ImGui::SetNavID(id, ImGuiNavLayer_Main, 0, ImRect());
    draw();
    assert(GImGui->NavId == id && GImGui->NavIdIsAlive);
    return ImGui::WindowRectRelToAbs(window, window->NavRectRel[ImGuiNavLayer_Main]);
}
