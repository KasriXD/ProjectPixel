#include "px/editor/ColliderFit.hpp"

#include "px/physics/Shapes.hpp"
#include "px/scene/Components.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace px::editor {

using namespace px::scene;

namespace {

// Numbers somebody can read (and type).
float neat(float v) { return std::round(v * 100.0f) / 100.0f; }
Vec2 neat(Vec2 v) { return {neat(v.x), neat(v.y)}; }

// The solid parts of a sprite's picture as a collider of its entity has them: around the
// entity's position, before that turns and mirrors it (an upright one does neither).
std::vector<std::vector<Vec2>> placed(const Sprite& sprite, const Transform& world,
                                      std::span<const std::vector<Vec2>> outlines, bool upright) {
    static const std::vector<std::vector<Vec2>> whole{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
    const Vec2 size{sprite.size.x * std::abs(world.scale.x), sprite.size.y * std::abs(world.scale.y)};
    const bool mirrorX = world.scale.x < 0.0f;
    const bool mirrorY = world.scale.y < 0.0f;
    const Turn turn = turnOf(static_cast<double>(world.rotation));
    std::vector<std::vector<Vec2>> out;
    for (const auto& outline : outlines.empty() ? std::span<const std::vector<Vec2>>(whole) : outlines) {
        auto& points = out.emplace_back();
        for (const Vec2 uv : outline) {
            const float u = sprite.flipX != mirrorX ? 1.0f - uv.x : uv.x;
            const float v = sprite.flipY != mirrorY ? 1.0f - uv.y : uv.y;
            const Vec2 drawn{(u - sprite.pivot.x) * size.x, (v - sprite.pivot.y) * size.y};
            points.push_back(upright ? turn.apply(drawn)
                                     : Vec2{mirrorX ? -drawn.x : drawn.x, mirrorY ? -drawn.y : drawn.y});
        }
    }
    return out;
}

// The outline with as few corners as show no difference.
std::vector<Vec2> polygonOf(const std::vector<Vec2>& outline) {
    constexpr std::size_t kMostCorners = 32;
    const Rect bounds = boundsAround(outline);
    const float stray = std::max(0.5f, std::max(bounds.w, bounds.h) / 128.0f);
    std::vector<Vec2> points = physics::simplified(outline, stray, kMostCorners);
    for (Vec2& p : points)
        p = neat(p);
    if (physics::polygonProblem(points).empty()) return points;
    points = physics::simplified(physics::convexHull(outline), stray, kMostCorners);
    for (Vec2& p : points)
        p = neat(p);
    return points;
}

} // namespace

bool canFitCollider(std::string_view component) {
    return component == "BoxCollider" || component == "CircleCollider" || component == "CapsuleCollider" ||
           component == "PolygonCollider";
}

Status fitCollider(SceneDocument& document, Entity entity, std::string_view component,
                   std::span<const std::vector<Vec2>> outlines) {
    Scene& scene = document.sceneForEdit();
    const ComponentInfo* info = findComponentType(component);
    if (info == nullptr || !canFitCollider(component)) {
        return makeError(ErrorCode::InvalidArgument, "{} is not a shape that can be fitted", component);
    }
    if (!scene.isAlive(entity) || !info->has(scene, entity)) {
        return makeError(ErrorCode::NotFound, "The entity has no {}", component);
    }
    const auto* sprite = scene.tryGet<Sprite>(entity);
    if (sprite == nullptr || scene.tryGet<Transform>(entity) == nullptr) {
        return makeError(ErrorCode::NotFound, "There is no picture to fit it to: the entity has no Sprite");
    }
    const Transform world = scene.worldTransform(entity);
    const auto partsFor = [&](const auto& collider) {
        bool upright = false;
        if constexpr (requires { collider.upright; }) upright = collider.upright;
        return placed(*sprite, world, outlines, upright);
    };
    const auto boundsFor = [&](const auto& collider) {
        const auto parts = partsFor(collider);
        Rect all = boundsAround(parts.front());
        for (const auto& part : parts)
            all = unite(all, boundsAround(part));
        return all;
    };
    // Something with no size at all (a picture of one line) is not a shape.
    const auto sizeOf = [](const Rect& r) { return neat({std::max(r.w, 0.5f), std::max(r.h, 0.5f)}); };

    std::vector<Vec2> points;
    if (component == "PolygonCollider") {
        points = polygonOf(partsFor(scene.get<PolygonCollider>(entity)).front());
        if (!physics::polygonProblem(points).empty()) {
            return makeError(ErrorCode::InvalidArgument, "The picture is too small or too thin for an outline");
        }
    }

    document.beginEdit(std::format("Fit {} to Picture", component));
    if (component == "BoxCollider") {
        auto& c = scene.get<BoxCollider>(entity);
        const Rect r = boundsFor(c);
        c.size = sizeOf(r);
        c.offset = neat(r.center());
    } else if (component == "CircleCollider") {
        auto& c = scene.get<CircleCollider>(entity);
        const Rect r = boundsFor(c);
        c.radius = neat(std::max((r.w + r.h) * 0.25f, 0.25f));
        c.offset = neat(r.center());
    } else if (component == "CapsuleCollider") {
        auto& c = scene.get<CapsuleCollider>(entity);
        const Rect r = boundsFor(c);
        c.size = sizeOf(r);
        c.offset = neat(r.center());
    } else {
        auto& c = scene.get<PolygonCollider>(entity);
        c.points = std::move(points);
        c.offset = {};
    }
    document.markChanged();
    document.endEdit();
    return {};
}

} // namespace px::editor
