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

} // namespace px::render
