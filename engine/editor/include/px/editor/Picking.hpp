#pragma once

#include "px/core/Math.hpp"
#include "px/scene/Layers.hpp"
#include "px/scene/Scene.hpp"

#include <vector>

// Geometry queries for the editor viewport: what is under the mouse, and
// the outline of an entity. Works on world coordinates only, so it is the
// same for any camera and is unit tested without graphics.
namespace px::editor {

// World-space bounds of what the entity draws or collides with: its sprite
// (rotation included, conservatively), tilemap and collider. Entities with a
// Transform but nothing visible get a square of `handleSize` around their
// position, so they can still be clicked. Empty for entities without a Transform.
[[nodiscard]] Rect entityBounds(const scene::Scene& scene, scene::Entity entity, float handleSize = 8.0f);

// How the editor's view shows the layers (docs/layers.md#in-studio): what is
// on a hidden or locked layer is not picked, and with the Parallax preview on
// each layer is seen through its own view of the editor camera (looking at
// `center` with `zoom`), so a point of the view is elsewhere in that layer.
// Without the preview every layer is where it is placed. Copies of a
// repeating layer are not picked (only the layer itself).
struct LayerViews {
    std::vector<int> skipped; // hidden or locked layer numbers
    bool preview = false;
    Vec2 center{};
    float zoom = 1.0f;
    std::vector<scene::LayerLook> looks; // scene::layerLooks()

    [[nodiscard]] static LayerViews of(const scene::Scene& scene, bool preview, Vec2 center, float zoom,
                                       std::vector<int> skipped = {});
    // Whether the entity draws on a hidden or locked layer.
    [[nodiscard]] bool skips(const scene::Scene& scene, scene::Entity entity) const;
    // A point of the view in the world of the entity's layer, and back.
    [[nodiscard]] Vec2 toEntity(const scene::Scene& scene, scene::Entity entity, Vec2 point) const;
    [[nodiscard]] Vec2 fromEntity(const scene::Scene& scene, scene::Entity entity, Vec2 point) const;

private:
    [[nodiscard]] const scene::Layer* layerOf(const scene::Scene& scene, scene::Entity entity) const;
};

// Entities under a world point, topmost first: sprites by layer (higher
// first, later in hierarchy order first within a layer), then colliders and
// handles of entities without sprites, then tilemaps where the tile under
// the point is not empty. Group entities (no Transform) are never hit.
// With `views`, through the layers' views (see LayerViews).
[[nodiscard]] std::vector<scene::Entity> pickAll(const scene::Scene& scene, Vec2 point, float handleSize = 8.0f,
                                                 const LayerViews* views = nullptr);
[[nodiscard]] scene::Entity pick(const scene::Scene& scene, Vec2 point, float handleSize = 8.0f,
                                 const LayerViews* views = nullptr);

// Entities whose bounds lie entirely inside `rect` (rectangle selection).
[[nodiscard]] std::vector<scene::Entity> entitiesInside(const scene::Scene& scene, const Rect& rect,
                                                        float handleSize = 8.0f, const LayerViews* views = nullptr);

struct TileCoord {
    int x = 0;
    int y = 0;
    bool inside = false; // within the map's width and height
};
// The tile cell of a tilemap entity at a world point.
[[nodiscard]] TileCoord tileAt(const scene::Scene& scene, scene::Entity tilemap, Vec2 point);

// Rounds v to the nearest multiple of `step` (step <= 0: unchanged).
[[nodiscard]] Vec2 snapToGrid(Vec2 v, float step);

} // namespace px::editor
