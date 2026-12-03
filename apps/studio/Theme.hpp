#pragma once

#include <imgui.h>

#include <optional>
#include <string_view>

// Studio's colour themes (docs/studio.md#themes): Pixel (the colourful
// default), Dark and Light. A theme sets Dear ImGui's colours, the text colours
// in UiHelpers.hpp and the palette below, which Studio's own drawing uses.
namespace px::studio::ui {

enum class Theme { Pixel, Dark, Light };

[[nodiscard]] std::string_view themeName(Theme theme);       // "pixel", "dark", "light"
[[nodiscard]] std::string_view themeLabel(Theme theme);      // "Pixel", "Dark", "Light"
[[nodiscard]] std::optional<Theme> themeFromName(std::string_view name);

struct Palette {
    ImU32 sidebar;         // the start page's sidebar, the toolbar's background
    ImU32 helpLine;        // the line at the bottom
    ImU32 card;            // cards on the start page
    ImU32 cardHover;
    ImU32 cardBorder;
    ImU32 cardBorderHover;
    ImU32 text;
    ImU32 textDim;
    ImU32 hoverFill;       // a toolbar button under the mouse
    ImU32 onFill;          // a toolbar switch that is on
    ImU32 onHoverFill;
    ImU32 labelDisabled;
    ImU32 banner;          // the start page's tutorial box
};

// Sets the theme; `scale` is the UI scale (sizes are scaled from the defaults again).
void applyTheme(Theme theme, float scale);
[[nodiscard]] Theme currentTheme();
[[nodiscard]] const Palette& palette();
[[nodiscard]] ImVec4 accentColor();
[[nodiscard]] ImVec4 headingColor();
[[nodiscard]] ImVec4 codeColor();
// A colour for a group of things ("Characters", "Physics"): section headers in
// the Toolbox and Properties get one each, the same every time.
[[nodiscard]] ImVec4 categoryColor(std::string_view category);

} // namespace px::studio::ui
