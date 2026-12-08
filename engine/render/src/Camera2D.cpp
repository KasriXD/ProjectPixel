#include "px/render/Camera2D.hpp"

#include <cmath>
#include <numbers>

namespace px::render {

namespace {

// Turns `v` by `degrees` clockwise on the screen (y points down).
Vec2 turn(Vec2 v, float degrees) {
    const float r = degrees * std::numbers::pi_v<float> / 180.0f;
    const float c = std::cos(r);
    const float s = std::sin(r);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

} // namespace

Vec2 Camera2D::viewOrigin() const {
    Vec2 origin = center - viewport * (0.5f / zoom);
    if (pixelSnap) {
        const float step = zoom * snap;
        origin.x = std::round(origin.x * step) / step;
        origin.y = std::round(origin.y * step) / step;
    }
    return origin;
}

Vec2 Camera2D::worldToScreen(Vec2 world) const {
    if (!turned()) return offset + (world - viewOrigin()) * zoom;
    // Around the middle of the view; the world turns the other way.
    const Vec2 middle = viewOrigin() + viewport * (0.5f / zoom);
    return offset + viewport * 0.5f + turn((world - middle) * zoom, -rotation);
}

Vec2 Camera2D::screenToWorld(Vec2 screen) const {
    if (!turned()) return (screen - offset) / zoom + viewOrigin();
    const Vec2 middle = viewOrigin() + viewport * (0.5f / zoom);
    return middle + turn(screen - offset - viewport * 0.5f, rotation) / zoom;
}

Rect Camera2D::worldRectToScreen(const Rect& world) const {
    if (!turned()) {
        const Vec2 p = worldToScreen(world.position());
        return {p.x, p.y, world.w * zoom, world.h * zoom};
    }
    const Vec2 middle = worldToScreen(world.center());
    return Rect::fromCenter(middle, {world.w * zoom, world.h * zoom});
}

float Camera2D::snapped(float v) const { return pixelSnap ? std::round(v * snap) / snap : v; }

Rect Camera2D::visibleWorldRect() const {
    const Vec2 origin = viewOrigin();
    const Rect view{origin.x, origin.y, viewport.x / zoom, viewport.y / zoom};
    if (!turned()) return view;
    // The turned view's corners, and a rectangle around them.
    const Vec2 middle = view.center();
    const Vec2 a = turn({view.w * 0.5f, view.h * 0.5f}, rotation);
    const Vec2 b = turn({view.w * 0.5f, -view.h * 0.5f}, rotation);
    const Vec2 half{std::max(std::abs(a.x), std::abs(b.x)), std::max(std::abs(a.y), std::abs(b.y))};
    return Rect::fromCenter(middle, half * 2.0f);
}

} // namespace px::render
