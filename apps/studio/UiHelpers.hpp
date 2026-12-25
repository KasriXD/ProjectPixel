#pragma once

#include "px/assets/AssetId.hpp"
#include "px/core/Color.hpp"
#include "px/core/Math.hpp"
#include "px/editor/SceneDocument.hpp"
#include "px/project/Tileset.hpp"
#include "px/render/TextureCache.hpp"
#include "px/scene/Services.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <string_view>

namespace px::studio {

class StudioApp;

namespace ui {

// Text colours of the current theme (Theme.cpp sets them; dark-theme values until then).
inline ImVec4 kErrorColor{1.0f, 0.42f, 0.42f, 1.0f};
inline ImVec4 kWarningColor{1.0f, 0.78f, 0.35f, 1.0f};
inline ImVec4 kDimColor{0.6f, 0.62f, 0.66f, 1.0f};
inline ImVec4 kAccentColor{0.45f, 0.75f, 1.0f, 1.0f};
inline ImVec4 kPrefabColor{0.78f, 0.62f, 1.0f, 1.0f}; // prefab instances
inline ImVec4 kPlayColor{1.0f, 0.6f, 0.2f, 1.0f};
inline ImVec4 kGoodColor{0.45f, 0.85f, 0.5f, 1.0f};

// Drag-and-drop payload types.
inline constexpr const char* kAssetPayload = "PX_ASSET";   // assets::AssetId
inline constexpr const char* kEntityPayload = "PX_ENTITY"; // Guid
inline constexpr const char* kLibraryPayload = "PX_LIBRARY"; // LibraryPayload

// Something dragged from the Toolbox.
struct LibraryPayload {
    enum class Kind : int { Object, Image, Behaviour, Shader, Effect } kind = Kind::Object;
    int object = -1;         // Object: index in the library; Effect: index in editor::effectLooks()
    assets::AssetId asset;   // Image, Behaviour, Shader
};

// Connects inspector widgets to the document's undo transactions.
//
// Widgets edit a copy of the value; when the copy changed, commit() opens a
// transaction (before the real value is touched), applies the change and
// marks the document changed. The transaction is closed when the widget is
// released, so a whole drag or a typed word is one undo step. While playing
// there is no document: changes go straight into the running game.
class EditSession {
public:
    void setDocument(editor::SceneDocument* doc) {
        if (doc != m_doc) close();
        m_doc = doc;
    }
    template <class Apply>
    bool commit(bool changed, std::string_view label, Apply&& apply) {
        if (changed) {
            if (!m_open) {
                if (m_doc != nullptr) m_doc->beginEdit(label);
                m_open = true;
            }
            apply();
            if (m_doc != nullptr) m_doc->markChanged();
        }
        if (m_open && (ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive()))) close();
        return changed;
    }
    // Closes a transaction left open when no widget is active any more.
    void endFrame() {
        if (m_open && !ImGui::IsAnyItemActive()) close();
    }
    void close() {
        if (m_open && m_doc != nullptr) m_doc->endEdit();
        m_open = false;
    }

private:
    editor::SceneDocument* m_doc = nullptr;
    bool m_open = false;
};

// Whether a number field changed to numbers a game can keep: 1e999 typed into one is more than any number here, so
// it does not count and the field shows its old value again.
[[nodiscard]] inline bool finite(bool changed, std::span<const float> values) {
    return changed && std::ranges::all_of(values, [](float v) { return std::isfinite(v); });
}

void helpMarker(std::string_view text);
// A collapsing section header in the colour of its category (Theme.hpp's categoryColor).
bool coloredHeader(const char* label, std::string_view category, bool* keep = nullptr,
                   ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_None);
// Marks a tile's collision inside the screen rectangle [a, b]: one-way floors
// get a bar at the top, slopes their surface line, tiles that do not block a
// cross; solid tiles nothing (unless `showSolid`). Tags add a dot.
void drawTileMarker(ImDrawList* dl, ImVec2 a, ImVec2 b, const project::TileInfo& info, bool showSolid = false);
// `text`, shortened with ".." (by whole UTF-8 characters) to fit `width`.
[[nodiscard]] std::string fitText(std::string text, float width);
// The tooltip of the last item (shown after a short pause). Every tooltip and
// explanation is also what the Help panel and the help line show while the mouse
// is over the item.
void tooltip(std::string_view text);
// A tooltip with a title and a shortcut: "Play (F5)" and what it does.
void explain(std::string_view title, std::string_view text, std::string_view shortcut = {});
struct Explanation {
    std::string title;
    std::string text;
    std::string shortcut;
};
// What the mouse was over last (empty before anything was explained).
[[nodiscard]] const Explanation& hoveredExplanation();
// A small round "?" button at the cursor (`diameter` 0: the frame height). True when clicked.
bool helpButton(const char* id, float diameter = 0.0f);
// Draws the "?" mark into [a, b] (for a "?" inside another widget).
void drawHelpMark(ImDrawList* dl, ImVec2 a, ImVec2 b, bool hovered);
// The card a "?" opens, by the mouse: open it with ImGui::OpenPopup(id) in the same
// ID scope. With `more`, it has a button of that name; true when it is clicked.
bool helpCard(const char* id, std::string_view title, std::string_view text, std::string_view more = {});
// True while the mouse is still over that item.
[[nodiscard]] bool explanationIsFresh();
void clearExplanation();
bool iconButton(const char* label, const char* tooltipText, bool enabled = true);
ImVec4 toImVec4(Color c);
Color fromImVec4(const ImVec4& v);
// Pixel art in the UI with hard pixels, placed on whole screen pixels (Dear
// ImGui's renderer smooths every picture unless asked not to).
void addPixelImage(ImDrawList* dl, ImTextureID texture, ImVec2 a, ImVec2 b, ImVec2 uv0 = {0, 0}, ImVec2 uv1 = {1, 1},
                   ImU32 tint = IM_COL32_WHITE);
// The icon (Icons.hpp) for what an entity is, from its components: "player",
// "camera", "light", "folder" for a group, ...
[[nodiscard]] const char* entityIcon(const scene::Scene& scene, scene::Entity entity);
// The icon of a service (World, Shared, ...).
[[nodiscard]] const char* serviceIcon(scene::ServiceKind kind);
// The icon for a kind of asset.
[[nodiscard]] const char* assetIcon(assets::AssetType type);
// A screen position rounded to a whole pixel of the window.
[[nodiscard]] ImVec2 snapToPixel(ImVec2 p);
// ImGui texture id for an SDL texture handle of the app's renderer.
ImTextureID textureId(StudioApp& app, unsigned int handle);
// Draws a texture asset (or part of it) fitted into `size`, keeping its aspect ratio.
// With an `id` the area is an invisible button (a drag source or click target), and
// the result is true when it was clicked (pressed and released on it).
bool textureImage(StudioApp& app, assets::AssetId texture, ImVec2 size, Rect source = {}, const char* id = nullptr);
// The same for a texture of another cache (the starter library's).
bool textureImage(StudioApp& app, render::TextureCache* cache, assets::AssetId texture, ImVec2 size, Rect source = {},
                  const char* id = nullptr);

} // namespace ui
} // namespace px::studio
