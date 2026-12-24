#include "SharedIds.hpp"

#include "px_imgui_hooks.h"

#include <format>

namespace px::studio {

SharedIds::~SharedIds() {
    if (m_watching) imgui_hooks::setItemHooks({}, {});
}

void SharedIds::beginFrame() {
    m_seen.clear();
    m_labels.clear();
    m_shared.clear();
    // Dear ImGui then reports every item it adds, also those scrolled out of view.
    ImGui::GetCurrentContext()->TestEngineHookItems = true;
    if (m_watching) return;
    m_watching = true;
    imgui_hooks::setItemHooks(
        [this](ImGuiID id, const ImRect& at, const ImGuiLastItemData* item) {
            // (Windows and scrollbars come without data; a few things may share an id on purpose.)
            if (item == nullptr || id == 0 || (item->ItemFlags & ImGuiItemFlags_AllowDuplicateId) != 0) return;
            const auto [known, isNew] = m_seen.emplace(id, at.Min);
            // (In the same place it is one thing: a field of several lines tells of itself twice.)
            if (isNew || (known->second.x == at.Min.x && known->second.y == at.Min.y)) return;
            m_shared.push_back({id, ImGui::GetCurrentWindow()->Name, known->second, at.Min});
        },
        [this](ImGuiID id, const char* label, ImGuiItemStatusFlags) {
            if (label != nullptr) m_labels[id] = label;
        });
}

std::vector<std::string> SharedIds::endFrame() {
    ImGui::GetCurrentContext()->TestEngineHookItems = false;
    std::vector<std::string> found;
    for (const Shared& s : m_shared) {
        if (!m_told.insert(s.id).second) continue;
        found.push_back(std::format("'{}' in {}, at {:.0f},{:.0f} and at {:.0f},{:.0f}", m_labels[s.id], s.window,
                                    s.first.x, s.first.y, s.second.x, s.second.y));
    }
    return found;
}

} // namespace px::studio
