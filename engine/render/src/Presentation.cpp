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

const char* screenKindName(ScreenKind kind) noexcept {
    return kind == ScreenKind::Phone ? "phone" : kind == ScreenKind::Tablet ? "tablet" : "computer";
}

ScreenKind screenKind(Vec2 outputPixels, float outputPerMm, bool mobile) {
    if (!mobile) return ScreenKind::Computer;
    if (!(outputPerMm > 0.0f)) return ScreenKind::Phone;
    const float shortMm = std::min(outputPixels.x, outputPixels.y) / outputPerMm;
    return shortMm < 100.0f ? ScreenKind::Phone : ScreenKind::Tablet;
}

UiScale computeUiScale(const UiScaleInput& in) {
    UiScale out;
    const Vec2 screen{static_cast<float>(std::max(in.screen.x, 1)), static_cast<float>(std::max(in.screen.y, 1))};
    const float gameScale = in.gameScale > 0.0f ? in.gameScale : 1.0f;
    out.size = screen;
    out.screenPerPixel = gameScale;
    // Screen pixels per letter pixel (the font is 8 pixels tall), whole.
    const float wanted = in.pointsPerLetter * std::max(in.displayScale, 0.1f) * std::max(in.textSize, 0.1f) / 8.0f;
    float perPixel = std::ceil(wanted - 0.001f);
    // The largest that still leaves the menu room: minSize UI pixels (or the
    // whole screen when the game itself is smaller than that).
    const float maxFactor = std::min(screen.x / static_cast<float>(std::max(in.minSize.x, 1)),
                                     screen.y / static_cast<float>(std::max(in.minSize.y, 1)));
    if (perPixel / gameScale > maxFactor) perPixel = std::floor(maxFactor * gameScale + 0.001f);
    const float factor = perPixel / gameScale;
    if (factor <= 1.0f) return out; // the game's own pixels are big enough
    out.factor = factor;
    out.size = {screen.x / factor, screen.y / factor};
    out.screenPerPixel = perPixel;
    return out;
}

float screenItemScale(float wanted, float gameScale, bool integer) {
    if (!(wanted > 1.0f)) return 1.0f;
    if (integer && gameScale >= 1.0f) {
        const float whole = std::round(wanted * gameScale) / gameScale;
        return std::max(1.0f, whole);
    }
    return wanted;
}

} // namespace px::render
