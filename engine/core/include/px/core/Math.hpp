#pragma once

#include <algorithm>
#include <cmath>
#include <span>

// Basic 2D math. World space is Y-down (docs/engine/coordinates.md).
namespace px {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const { return {x / s, y / s}; }
    constexpr Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    constexpr Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
    constexpr bool operator==(const Vec2&) const = default;
};

constexpr Vec2 operator*(float s, Vec2 v) { return {v.x * s, v.y * s}; }

// Component-wise product.
constexpr Vec2 mul(Vec2 a, Vec2 b) { return {a.x * b.x, a.y * b.y}; }
inline float length(Vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

struct Vec2i {
    int x = 0;
    int y = 0;
    constexpr bool operator==(const Vec2i&) const = default;
};

// Axis-aligned rectangle: (x, y) is the top-left corner (Y-down).
struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    static constexpr Rect fromCenter(Vec2 center, Vec2 size) {
        return {center.x - size.x * 0.5f, center.y - size.y * 0.5f, size.x, size.y};
    }

    constexpr float left() const { return x; }
    constexpr float right() const { return x + w; }
    constexpr float top() const { return y; }
    constexpr float bottom() const { return y + h; }
    constexpr Vec2 position() const { return {x, y}; }
    constexpr Vec2 size() const { return {w, h}; }
    constexpr Vec2 center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    constexpr bool empty() const { return w <= 0.0f || h <= 0.0f; }

    constexpr bool contains(Vec2 p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }

    // Strict overlap: rectangles that merely touch do not intersect.
    constexpr bool intersects(const Rect& o) const {
        return x < o.x + o.w && x + w > o.x && y < o.y + o.h && y + h > o.y;
    }

    constexpr Rect translated(Vec2 d) const { return {x + d.x, y + d.y, w, h}; }
    constexpr bool operator==(const Rect&) const = default;
};

// Smallest rectangle containing both.
constexpr Rect unite(const Rect& a, const Rect& b) {
    const float l = std::min(a.left(), b.left());
    const float t = std::min(a.top(), b.top());
    const float r = std::max(a.right(), b.right());
    const float btm = std::max(a.bottom(), b.bottom());
    return {l, t, r - l, btm - t};
}

// Smallest rectangle around all points (nothing: an empty one at 0, 0).
constexpr Rect boundsAround(std::span<const Vec2> points) {
    if (points.empty()) return {};
    Vec2 low = points.front();
    Vec2 high = low;
    for (const Vec2 p : points) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    return {low.x, low.y, high.x - low.x, high.y - low.y};
}

constexpr float lerp(float a, float b, float t) { return a + (b - a) * t; }

// From angle `a` towards angle `b` (degrees), the short way round: from 350 to
// 10 it passes 0, not 180. Exactly `a` at t <= 0 and exactly `b` at t >= 1.
inline float lerpAngle(float a, float b, float t) {
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    float d = std::fmod(b - a, 360.0f);
    if (d > 180.0f) {
        d -= 360.0f;
    } else if (d < -180.0f) {
        d += 360.0f;
    }
    return a + d * t;
}

// Moves current towards target by at most maxDelta (maxDelta >= 0).
constexpr float approach(float current, float target, float maxDelta) {
    if (current < target) return std::min(current + maxDelta, target);
    if (current > target) return std::max(current - maxDelta, target);
    return target;
}

constexpr float signOf(float v) { return v > 0.0f ? 1.0f : (v < 0.0f ? -1.0f : 0.0f); }

constexpr float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
// Positive when turning from `a` to `b` goes clockwise on the screen (Y points down).
constexpr float cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

// --- Turning --------------------------------------------------------------------------------

// A turn by an angle, kept as its cosine and sine. Positive angles are
// clockwise on the screen (Y points down).
struct Turn {
    float c = 1.0f;
    float s = 0.0f;

    [[nodiscard]] constexpr Vec2 apply(Vec2 v) const { return {v.x * c - v.y * s, v.x * s + v.y * c}; }
    [[nodiscard]] constexpr Vec2 undo(Vec2 v) const { return {v.x * c + v.y * s, v.y * c - v.x * s}; }
    constexpr bool operator==(const Turn&) const = default;
};

// The turn by `degrees`. The standard library's sine and cosine may differ in
// the last digit from one system to the next; these are worked out with plain
// additions and multiplications, so a game turns things exactly the same way
// on every computer, phone and server. Quarter turns are exact.
[[nodiscard]] Turn turnOf(double degrees);

// The direction (x, y) as an angle in degrees, -180 to 180 (0: to the right,
// 90: down). The same everywhere, like turnOf. (0, 0) gives 0.
[[nodiscard]] float angleOf(double x, double y);

// `degrees` as the same direction between -180 (left out) and 180.
[[nodiscard]] float wrapAngle(float degrees);

} // namespace px
