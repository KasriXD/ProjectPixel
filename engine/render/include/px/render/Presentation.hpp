#pragma once

#include "px/core/Math.hpp"

// Where the game's picture goes on a screen of any shape
// (docs/input-devices.md#screen-shapes): inside the screen's safe area (away
// from notches, rounded corners and the home bar), as large as fits, either
// at whole-number scales (crisp pixels) or any scale, and with Expand the
// game's own screen grows on the longer side instead of leaving borders.
namespace px::render {

struct PresentationInput {
    Vec2i base;            // the game's resolution (project settings)
    Rect safe;             // the safe area, in the screen's pixels
    bool integer = true;   // whole-number scales only
    bool expand = false;   // show more of the world instead of borders
    float maxExpand = 2.0f; // at most this much longer than the base on that side
};

struct PresentationLayout {
    Vec2i size;     // the game's screen now (the base, or larger with Expand)
    float scale = 1.0f; // screen pixels per game pixel
    Rect area;      // where the game's picture is, in screen pixels
};

[[nodiscard]] PresentationLayout computePresentation(const PresentationInput& in);

// What kind of screen a game is on (docs/game-ui.md#phones-and-tablets).
enum class ScreenKind { Computer, Tablet, Phone };
[[nodiscard]] const char* screenKindName(ScreenKind kind) noexcept; // "computer", "tablet", "phone"
// Phones and tablets by the screen's shorter side: under 100 mm is a phone.
// `outputPerMm` 0 (unknown) on a phone or tablet counts as a phone.
[[nodiscard]] ScreenKind screenKind(Vec2 outputPixels, float outputPerMm, bool mobile);

// The size of the player's own text and menus (the HUD, the pause menu, chat,
// notices; docs/input-devices.md#text-size): letters at least `pointsPerLetter`
// tall in the system's points (16 points: about 2.5 mm on phones, 4 mm on
// computers, which are seen from further away), in whole screen pixels per
// letter pixel so the pixel font stays crisp, never smaller than the game's own
// pixels (pixel games look as they always did) and never so large that the
// menu stops fitting (`minSize` of these larger pixels).
struct UiScaleInput {
    Vec2i screen{320, 180};      // the game's screen (game pixels)
    float gameScale = 1.0f;      // screen pixels per game pixel
    float displayScale = 1.0f;   // screen pixels per point (the system's own text scale)
    float textSize = 1.0f;       // the player's choice: 1 normal, 1.5 large, 2 largest
    float pointsPerLetter = 16.0f;
    Vec2i minSize{200, 112}; // the menu scrolls; its rows are at most 25 letters wide
};
struct UiScale {
    float factor = 1.0f;          // game pixels per UI pixel (1: drawn in game pixels, as before)
    Vec2 size{320.0f, 180.0f};    // the screen in UI pixels
    float screenPerPixel = 1.0f;  // screen pixels per UI pixel
};
[[nodiscard]] UiScale computeUiScale(const UiScaleInput& in);

// How much larger the game's screen items are drawn (a creator's phone or
// tablet scale): at least 1, and for games drawn at whole-number scales,
// rounded to whole screen pixels per game pixel so pixel art stays crisp.
[[nodiscard]] float screenItemScale(float wanted, float gameScale, bool integer);

} // namespace px::render
