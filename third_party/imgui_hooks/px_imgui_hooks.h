// Dear ImGui's "test engine" hooks (IMGUI_ENABLE_TEST_ENGINE), used by
// px-player's launcher to check its layout on phone screens
// (docs/launcher.md#on-a-phone): ImGui reports every item it adds (its id,
// rectangle and kind), and the launcher checks sizes and edges. The hooks do
// nothing unless ImGuiContext::TestEngineHookItems is set, which only the
// launcher's test runs do. Ours, not part of the vendored Dear ImGui.
#pragma once

#include <functional>

#include "imgui.h"
#include "imgui_internal.h"

namespace px::imgui_hooks {

// An item was added: its id, rectangle (screen units) and data (null for windows).
using ItemAddFn = std::function<void(ImGuiID, const ImRect&, const ImGuiLastItemData*)>;
// More about an item: its label and status (ImGuiItemStatusFlags_Inputable, _Checkable...).
using ItemInfoFn = std::function<void(ImGuiID, const char*, ImGuiItemStatusFlags)>;

// Empty functions: nothing is reported.
void setItemHooks(ItemAddFn add, ItemInfoFn info);

} // namespace px::imgui_hooks
