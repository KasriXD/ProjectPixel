#pragma once

#include "px/core/Color.hpp"
#include "px/core/Math.hpp"

namespace px::render {

// Maps world coordinates to screen (virtual-resolution) pixels.
// Screen = offset + (world - viewOrigin) * zoom, where viewOrigin is the
// world point at the top-left of the view. A turned camera (rotation)
// turns the world around the middle of its view (docs/cameras.md).
struct Camera2D {
    Vec2 center{};                // world point at the centre of the view
    float zoom = 1.0f;            // screen pixels per world unit
    Vec2 viewport{320.0f, 180.0f}; // the view's size in virtual pixels
    // Several cameras: where the view's top-left is on the screen (its area).
    Vec2 offset{};
    // Degrees the camera is turned clockwise: the world turns the other way.
    float rotation = 0.0f;
    // Filled behind the view in its area before drawing (none when see-through).
    Color background{0, 0, 0, 0};
    // A frame drawn inside its area over the view (see-through: none), this many game pixels wide.
    Color border{0, 0, 0, 0};
    float borderWidth = 1.0f;
    bool pixelSnap = true;        // align the view to whole screen pixels (crisp pixel art)
    // The pixels things are aligned to, per game pixel: 1 aligns them to the
    // game's own pixels (pixel movement); a game with smooth movement shown
    // 2.5 times larger aligns them to the screen's (2.5), so they move
    // smoothly (docs/smooth-movement.md).
    float snap = 1.0f;
    // Smooth movement (docs/smooth-movement.md): pixel-art sprites drawn with
    // soft edges between their pixels (SpriteDraw::smoothPixels).
    bool smoothPixelArt = false;

    [[nodiscard]] bool turned() const { return rotation != 0.0f; }
    // The view's area on the screen.
    [[nodiscard]] Rect area() const { return {offset.x, offset.y, viewport.x, viewport.y}; }
    // The world point at the top-left of the view (of a turned camera: before turning).
    [[nodiscard]] Vec2 viewOrigin() const;
    [[nodiscard]] Vec2 worldToScreen(Vec2 world) const;
    [[nodiscard]] Vec2 screenToWorld(Vec2 screen) const;
    // A world rectangle on the screen. A turned camera turns it too: this is
    // then the unturned rectangle around where its middle lands, to be drawn
    // turned by -rotation around its middle.
    [[nodiscard]] Rect worldRectToScreen(const Rect& world) const;
    // The part of the world the view shows (of a turned camera: a rectangle around all of it).
    [[nodiscard]] Rect visibleWorldRect() const;
    // `v` (game pixels) on the nearest pixel `snap` aligns to (itself without pixelSnap).
    [[nodiscard]] float snapped(float v) const;
};

} // namespace px::render
