#pragma once

#include "px/render/Renderer2D.hpp"

#include <imgui.h>

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace px::studio {

// Studio's pixel icons (apps/studio/icons.png, drawn by tools/studio_icons.py and
// compiled in): 16 x 16 pictures found by name ("play", "save", "light", ...).
class Icons {
public:
    // Makes the texture; false (and no icons) if the picture could not be read.
    bool load(render::IRenderer2D& renderer);
    void release(render::IRenderer2D& renderer);

    [[nodiscard]] bool has(std::string_view name) const;
    // Draws the icon into [a, b] (nothing if there is no such icon).
    void draw(ImDrawList* dl, ImTextureID texture, std::string_view name, ImVec2 a, ImVec2 b,
              ImU32 tint = IM_COL32_WHITE) const;
    [[nodiscard]] render::TextureHandle texture() const { return m_texture; }
    [[nodiscard]] std::size_t count() const { return m_index.size(); }

private:
    render::TextureHandle m_texture = render::kNoTexture;
    int m_columns = 8;
    ImVec2 m_sheetSize{0, 0};
    std::unordered_map<std::string, int> m_index;
    std::vector<bool> m_mono; // white and grey only: drawn in the text colour on light themes
};

} // namespace px::studio
