#include "px/scene/Components.hpp"

#include <algorithm>

#include <cmath>
#include <numbers>

namespace px::scene {

namespace {

// Rotation by `degrees` clockwise in Y-down coordinates. Exactly zero
// rotation skips the trigonometry so unrotated hierarchies stay exact (and
// therefore identical on every platform).
Vec2 rotate(Vec2 v, float degrees) {
    if (degrees == 0.0f) return v;
    const double radians = static_cast<double>(degrees) * std::numbers::pi / 180.0;
    const auto c = static_cast<float>(std::cos(radians));
    const auto s = static_cast<float>(std::sin(radians));
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

float safeDivide(float value, float by) { return by == 0.0f ? 0.0f : value / by; }

} // namespace

Vec2 transformPoint(const Transform& space, Vec2 local) {
    return space.position + rotate(mul(space.scale, local), space.rotation);
}

Vec2 inverseTransformPoint(const Transform& space, Vec2 point) {
    const Vec2 unrotated = rotate(point - space.position, -space.rotation);
    return {safeDivide(unrotated.x, space.scale.x), safeDivide(unrotated.y, space.scale.y)};
}

Transform compose(const Transform& parent, const Transform& local) {
    Transform world;
    world.position = transformPoint(parent, local.position);
    world.rotation = parent.rotation + local.rotation;
    world.scale = mul(parent.scale, local.scale);
    return world;
}

float cameraShakeLeft(const Camera& camera, float now) {
    if (camera.shake <= 0.0f || camera.shakeLength <= 0.0f) return 0.0f;
    return std::clamp(camera.shakeLength - (now - camera.shakeStart), 0.0f, camera.shakeLength);
}

void shakeCamera(Camera& camera, float strength, float seconds, float now) {
    if (!(strength > 0.0f) || !(seconds > 0.0f)) return;
    const float left = cameraShakeLeft(camera, now);
    if (left > 0.0f && strength < camera.shake * left / camera.shakeLength) return;
    camera.shake = strength;
    camera.shakeLength = seconds;
    camera.shakeStart = now;
}

std::optional<Transform> blendTransforms(const Transform& from, const Transform& to, float t, float jump) {
    const Vec2 d = to.position - from.position;
    if (d.x * d.x + d.y * d.y > jump * jump) return std::nullopt;
    if (t <= 0.0f) return from;
    if (t >= 1.0f) return to;
    Transform out;
    out.position = from.position + d * t;
    out.rotation = lerpAngle(from.rotation, to.rotation, t);
    const auto scale = [t](float a, float b) {
        if ((a < 0.0f) != (b < 0.0f)) return t < 0.5f ? a : b; // a flip: no squash through zero
        return lerp(a, b, t);
    };
    out.scale = {scale(from.scale.x, to.scale.x), scale(from.scale.y, to.scale.y)};
    return out;
}

} // namespace px::scene
