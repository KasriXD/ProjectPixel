#pragma once

#include <imgui.h>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace px::studio {

// The smoke test's watch over ids. Dear ImGui knows a button, a field or a tile by an id made
// of its name and the names around it. Two that share an id are one thing to it: a click on one
// can count for the other, and a "Programmer error" box shows over them.
class SharedIds {
public:
    ~SharedIds();
    // After ImGui::NewFrame(): what is drawn from now on is watched.
    void beginFrame();
    // After everything was drawn: what shares an id and was not told before
    // ("'icon' in Toolbox/items, at 28,290 and at 28,426").
    std::vector<std::string> endFrame();

private:
    struct Shared {
        ImGuiID id = 0;
        std::string window;
        ImVec2 first{};
        ImVec2 second{};
    };
    bool m_watching = false;
    std::unordered_map<ImGuiID, ImVec2> m_seen; // in this frame, and where
    std::unordered_map<ImGuiID, std::string> m_labels;
    std::vector<Shared> m_shared;
    std::unordered_set<ImGuiID> m_told;
};

} // namespace px::studio
