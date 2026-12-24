#pragma once

#include "px/core/Math.hpp"
#include "px/core/Result.hpp"
#include "px/editor/SceneDocument.hpp"
#include "px/scene/Scene.hpp"

#include <span>
#include <string_view>
#include <vector>

// Colliders that fit what is drawn: Studio's "Fit to Picture"
// (docs/physics.md#fitting-a-shape-to-its-picture).
namespace px::editor {

// Whether it is a component that fitCollider() knows.
[[nodiscard]] bool canFitCollider(std::string_view component);

// Gives the collider `component` ("BoxCollider", "CircleCollider", "CapsuleCollider" or
// "PolygonCollider") of `entity` the place and size its Sprite's picture has: that of a
// box, a circle or a capsule around the solid parts of it, or the outline of the largest
// part. One undo step.
//
// `outlines`: the solid parts of the picture, from 0 to 1 across what the sprite shows
// of it, the largest first (render::pictureOutlines makes them). None: all of it is solid.
[[nodiscard]] Status fitCollider(SceneDocument& document, scene::Entity entity, std::string_view component,
                                 std::span<const std::vector<Vec2>> outlines);

} // namespace px::editor
