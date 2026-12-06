// See px_imgui_hooks.h.
#include "px_imgui_hooks.h"

#include <utility>

namespace {
px::imgui_hooks::ItemAddFn g_add;
px::imgui_hooks::ItemInfoFn g_info;
} // namespace

namespace px::imgui_hooks {
void setItemHooks(ItemAddFn add, ItemInfoFn info) {
    g_add = std::move(add);
    g_info = std::move(info);
}
} // namespace px::imgui_hooks

// The functions Dear ImGui calls with IMGUI_ENABLE_TEST_ENGINE.
void ImGuiTestEngineHook_ItemAdd(ImGuiContext*, ImGuiID id, const ImRect& bb, const ImGuiLastItemData* item) {
    if (g_add) g_add(id, bb, item);
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID id, const char* label, ImGuiItemStatusFlags flags) {
    if (g_info) g_info(id, label, flags);
}

void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}

const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) { return nullptr; }
