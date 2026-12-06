#include "px/render/Presentation.hpp"

#include <algorithm>
#include <cmath>

namespace px::render {

PresentationLayout computePresentation(const PresentationInput& in) {
    PresentationLayout out;
    const Vec2i base{std::max(in.base.x, 1), std::max(in.base.y, 1)};
    out.size = base;
    const float sw = std::max(in.safe.w, 1.0f);
    const float sh = std::max(in.safe.h, 1.0f);
    const float fx = sw / static_cast<float>(base.x);
    const float fy = sh / static_cast<float>(base.y);
    const float fit = std::min(fx, fy);
    // Whole numbers when at least 1 fits (a window smaller than the game
    // shrinks it smoothly rather than cropping it).
    out.scale = in.integer && fit >= 1.0f ? std::floor(fit) : fit;
    if (in.expand) {
        // Only the side the screen has room on grows; the other keeps the
        // game's size, so the game is never squeezed.
        const bool wider = fx > fy;
        if (wider) {
            const int grown = static_cast<int>(std::floor(sw / out.scale));
            out.size.x = std::clamp(grown, base.x, static_cast<int>(std::floor(static_cast<float>(base.x) * in.maxExpand)));
        } else {
            const int grown = static_cast<int>(std::floor(sh / out.scale));
            out.size.y = std::clamp(grown, base.y, static_cast<int>(std::floor(static_cast<float>(base.y) * in.maxExpand)));
        }
    }
    const float w = static_cast<float>(out.size.x) * out.scale;
    const float h = static_cast<float>(out.size.y) * out.scale;
    out.area = {std::round(in.safe.x + (sw - w) * 0.5f), std::round(in.safe.y + (sh - h) * 0.5f), w, h};
    return out;
}

} // namespace px::render
