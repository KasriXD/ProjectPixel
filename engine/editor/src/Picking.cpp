#include "px/editor/Picking.hpp"

#include "px/scene/Colliders.hpp"
#include "px/scene/Services.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>

namespace px::editor {

using namespace px::scene;

namespace {

// The 24 x 32 figure of an Avatar (docs/avatars.md).
Rect avatarRect(const Avatar& a, const Transform& world) {
    const Vec2 scale{std::abs(world.scale.x), std::abs(world.scale.y)};
    return Rect::fromCenter({world.position.x + a.offset.x * scale.x, world.position.y + a.offset.y * scale.y},
                            {24.0f * scale.x, 32.0f * scale.y});
}

Rect spriteRect(const Sprite& sprite, const Transform& world) {
    const Vec2 size{sprite.size.x * std::abs(world.scale.x), sprite.size.y * std::abs(world.scale.y)};
    return {world.position.x - size.x * sprite.pivot.x, world.position.y - size.y * sprite.pivot.y, size.x, size.y};
}

// Whether a world point hits a sprite, honouring rotation around the position.
bool spriteContains(const Sprite& sprite, const Transform& world, Vec2 point) {
    if (world.rotation != 0.0f) {
        point = world.position + turnOf(static_cast<double>(world.rotation)).undo(point - world.position);
    }
    return spriteRect(sprite, world).contains(point);
}

Rect handleRect(Vec2 position, float handleSize) {
    return Rect::fromCenter(position, {handleSize, handleSize});
}

} // namespace

LayerViews LayerViews::of(const Scene& scene, bool preview, Vec2 center, float zoom, std::vector<int> skipped) {
    LayerViews out;
    out.skipped = std::move(skipped);
    out.preview = preview;
    out.center = center;
    out.zoom = zoom;
    out.looks = layerLooks(scene);
    return out;
}

const Layer* LayerViews::layerOf(const Scene& scene, Entity entity) const {
    const std::optional<int> number = drawLayerOf(scene, entity);
    if (!number) return nullptr;
    const LayerLook* look = findLayer(looks, *number);
    return look != nullptr ? &look->layer : nullptr;
}

bool LayerViews::skips(const Scene& scene, Entity entity) const {
    const std::optional<int> number = drawLayerOf(scene, entity);
    if (!number) return false;
    if (std::find(skipped.begin(), skipped.end(), *number) != skipped.end()) return true;
    const Layer* layer = layerOf(scene, entity);
    return layer != nullptr && !layer->visible;
}

Vec2 LayerViews::toEntity(const Scene& scene, Entity entity, Vec2 point) const {
    const Layer* layer = preview ? layerOf(scene, entity) : nullptr;
    if (layer == nullptr) return point;
    return toLayer(layerView(*layer, center, zoom, 0.0), center, zoom, point);
}

Vec2 LayerViews::fromEntity(const Scene& scene, Entity entity, Vec2 point) const {
    const Layer* layer = preview ? layerOf(scene, entity) : nullptr;
    if (layer == nullptr) return point;
    return fromLayer(layerView(*layer, center, zoom, 0.0), center, zoom, point);
}

Rect entityBounds(const Scene& scene, Entity entity, float handleSize) {
    if (scene.tryGet<Transform>(entity) == nullptr) return {};
    const Transform world = scene.worldTransform(entity);
    bool any = false;
    Rect bounds;
    const auto add = [&](const Rect& r) {
        bounds = any ? unite(bounds, r) : r;
        any = true;
    };
    if (const auto* sprite = scene.tryGet<Sprite>(entity)) {
        Rect r = spriteRect(*sprite, world);
        if (world.rotation != 0.0f) {
            // Around its corners where they are now.
            const Turn turn = turnOf(static_cast<double>(world.rotation));
            std::array corners{Vec2{r.x, r.y}, Vec2{r.x + r.w, r.y}, Vec2{r.x + r.w, r.y + r.h}, Vec2{r.x, r.y + r.h}};
            for (Vec2& corner : corners)
                corner = world.position + turn.apply(corner - world.position);
            r = boundsAround(corners);
        }
        add(r);
    }
    if (const auto* a = scene.tryGet<Avatar>(entity)) add(avatarRect(*a, world));
    if (const auto* map = scene.tryGet<Tilemap>(entity)) add(map->worldBounds(world.position));
    for (const ColliderPiece& piece : collidersOf(scene, entity))
        add(physics::boundsOf(piece.shape));
    if (!any) add(handleRect(world.position, handleSize));
    return bounds;
}

std::vector<Entity> pickAll(const Scene& scene, Vec2 viewPoint, float handleSize, const LayerViews* views) {
    struct Hit {
        Entity entity;
        int tier;  // 2 = sprite, 1 = collider/handle, 0 = tile
        int layer;
        std::size_t order;
    };
    std::vector<Hit> hits;
    const auto& entities = scene.entities();
    const scene::WorldFilter level(scene); // what services hold is not in the level
    for (std::size_t i = 0; i < entities.size(); ++i) {
        const Entity e = entities[i];
        if (scene.tryGet<Transform>(e) == nullptr || !level.inWorld(e)) continue;
        if (views != nullptr && views->skips(scene, e)) continue;
        const Vec2 point = views != nullptr ? views->toEntity(scene, e, viewPoint) : viewPoint;
        const Transform world = scene.worldTransform(e);
        const auto* sprite = scene.tryGet<Sprite>(e);
        if (sprite != nullptr && spriteContains(*sprite, world, point)) {
            hits.push_back({e, 2, sprite->layer, i});
            continue;
        }
        if (const auto* a = scene.tryGet<Avatar>(e); a != nullptr && avatarRect(*a, world).contains(point)) {
            hits.push_back({e, 2, a->layer, i});
            continue;
        }
        const auto pieces = collidersOf(scene, e);
        if (std::ranges::any_of(pieces,
                                [&](const ColliderPiece& p) { return physics::containsPoint(p.shape, point); })) {
            hits.push_back({e, 1, INT_MAX, i});
            continue;
        }
        const auto* map = scene.tryGet<Tilemap>(e);
        if (map != nullptr) {
            const TileCoord tile = tileAt(scene, e, point);
            if (tile.inside && map->tileAt(tile.x, tile.y) >= 0) hits.push_back({e, 0, map->layer, i});
            continue;
        }
        if (sprite == nullptr && handleRect(world.position, handleSize).contains(point)) {
            hits.push_back({e, 1, INT_MAX, i});
        }
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (a.tier != b.tier) return a.tier > b.tier;
        if (a.layer != b.layer) return a.layer > b.layer;
        return a.order > b.order;
    });
    std::vector<Entity> out;
    out.reserve(hits.size());
    for (const Hit& h : hits) out.push_back(h.entity);
    return out;
}

Entity pick(const Scene& scene, Vec2 point, float handleSize, const LayerViews* views) {
    const auto hits = pickAll(scene, point, handleSize, views);
    return hits.empty() ? kNullEntity : hits.front();
}

std::vector<Entity> entitiesInside(const Scene& scene, const Rect& viewRect, float handleSize,
                                   const LayerViews* views) {
    std::vector<Entity> out;
    const scene::WorldFilter world(scene);
    for (const Entity e : scene.entities()) {
        if (!world.inWorld(e)) continue;
        if (views != nullptr && views->skips(scene, e)) continue;
        Rect rect = viewRect;
        if (views != nullptr) {
            // A layer's view only moves and scales: the corners say where the rectangle is in it.
            const Vec2 a = views->toEntity(scene, e, {viewRect.left(), viewRect.top()});
            const Vec2 b = views->toEntity(scene, e, {viewRect.right(), viewRect.bottom()});
            rect = {std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y)};
        }
        const Rect b = entityBounds(scene, e, handleSize);
        if (b.empty()) continue;
        if (b.left() >= rect.left() && b.right() <= rect.right() && b.top() >= rect.top() &&
            b.bottom() <= rect.bottom()) {
            out.push_back(e);
        }
    }
    return out;
}

TileCoord tileAt(const Scene& scene, Entity tilemap, Vec2 point) {
    TileCoord out;
    const auto* map = scene.tryGet<Tilemap>(tilemap);
    if (map == nullptr || map->tileSize.x <= 0.0f || map->tileSize.y <= 0.0f) return out;
    const Vec2 origin = scene.worldPosition(tilemap);
    out.x = static_cast<int>(std::floor((point.x - origin.x) / map->tileSize.x));
    out.y = static_cast<int>(std::floor((point.y - origin.y) / map->tileSize.y));
    out.inside = out.x >= 0 && out.y >= 0 && out.x < map->width && out.y < map->height;
    return out;
}

Vec2 snapToGrid(Vec2 v, float step) {
    if (step <= 0.0f) return v;
    return {std::round(v.x / step) * step, std::round(v.y / step) * step};
}

} // namespace px::editor
