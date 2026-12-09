#pragma once

#include "px/core/Math.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"

#include <optional>
#include <span>
#include <vector>

// Drawing layers (docs/layers.md): every sprite, tilemap, text, avatar,
// particle effect and world panel has a layer number; a Layer item in the
// Layers service gives a number a name and settings. A camera draws each
// layer through a view of its own: moved for parallax and drifting, zoomed
// by the layer's zoom rate. These are the sums, without graphics, so the
// renderer, Studio and the tests share them.
namespace px::scene {

// One named layer: its settings and its item in Layers.
struct LayerLook {
    Layer layer;
    Entity entity = kNullEntity;
};

// The scene's layers (the Layer items in Layers), by number. When two have
// the same number, the first in the tree counts.
[[nodiscard]] std::vector<LayerLook> layerLooks(const Scene& scene);
// The settings for a layer number among `looks` (nullptr: a plain layer).
[[nodiscard]] const LayerLook* findLayer(std::span<const LayerLook> looks, int number);
// The layer an entity draws on: that of its Sprite, else its Avatar, Tilemap,
// ParticleEmitter, or a Text, Panel or Bar in the world. None for the rest
// (and for screen items).
[[nodiscard]] std::optional<int> drawLayerOf(const Scene& scene, Entity entity);

// Every layer number in use: the named layers and those of what the world
// draws (drawLayerOf), back to front (lowest first), each once.
[[nodiscard]] std::vector<int> layersInUse(const Scene& scene);

// Where a camera looking at `center` with `zoom` (screen pixels per world
// unit) sees a layer from: the middle and zoom of the layer's own view, after
// `seconds` of drifting (Layer::scroll).
struct LayerView {
    Vec2 center;
    float zoom = 1.0f;
};
[[nodiscard]] LayerView layerView(const Layer& layer, Vec2 center, float zoom, double seconds);
// A point of the camera's view (where the camera would show it without
// layers) in the layer's own world, and back.
[[nodiscard]] Vec2 toLayer(const LayerView& view, Vec2 center, float zoom, Vec2 point);
[[nodiscard]] Vec2 fromLayer(const LayerView& view, Vec2 center, float zoom, Vec2 point);
// The copies of a repeating layer that cover `visible` (a rectangle of the
// layer's own world): how far each copy is moved, the first copy (no move)
// included. One copy (none moved) when the layer does not repeat. At most
// `limit` copies (the nearest ones).
[[nodiscard]] std::vector<Vec2> layerCopies(const Layer& layer, const Rect& visible, int limit = 256);

} // namespace px::scene
