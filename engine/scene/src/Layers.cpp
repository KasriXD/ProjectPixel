#include "px/scene/Layers.hpp"

#include "px/scene/Services.hpp"

#include <algorithm>
#include <cmath>

namespace px::scene {

std::vector<LayerLook> layerLooks(const Scene& scene) {
    std::vector<LayerLook> out;
    const Entity service = findService(scene, ServiceKind::Layers);
    if (service.isNull()) return out;
    for (const Entity e : scene.children(service)) {
        const auto* layer = scene.tryGet<Layer>(e);
        if (layer == nullptr) continue;
        if (std::any_of(out.begin(), out.end(), [&](const LayerLook& l) { return l.layer.number == layer->number; })) {
            continue; // the first with this number counts
        }
        out.push_back({*layer, e});
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const LayerLook& a, const LayerLook& b) { return a.layer.number < b.layer.number; });
    return out;
}

const LayerLook* findLayer(std::span<const LayerLook> looks, int number) {
    const auto it = std::lower_bound(looks.begin(), looks.end(), number,
                                     [](const LayerLook& l, int n) { return l.layer.number < n; });
    return it != looks.end() && it->layer.number == number ? &*it : nullptr;
}

std::optional<int> drawLayerOf(const Scene& scene, Entity entity) {
    if (const auto* s = scene.tryGet<Sprite>(entity)) return s->layer;
    if (const auto* a = scene.tryGet<Avatar>(entity)) return a->layer;
    if (const auto* m = scene.tryGet<Tilemap>(entity)) return m->layer;
    if (const auto* p = scene.tryGet<ParticleEmitter>(entity)) return p->layer;
    if (const auto* t = scene.tryGet<Text>(entity); t != nullptr && !t->screen) return t->layer;
    if (const auto* p = scene.tryGet<Panel>(entity); p != nullptr && !p->screen) return p->layer;
    if (const auto* b = scene.tryGet<Bar>(entity); b != nullptr && !b->screen) return b->layer;
    return std::nullopt;
}

std::vector<int> layersInUse(const Scene& scene) {
    std::vector<int> out;
    for (const LayerLook& look : layerLooks(scene))
        out.push_back(look.layer.number);
    const WorldFilter world(scene);
    for (const Entity e : scene.entities()) {
        if (!world.inWorld(e)) continue;
        if (const std::optional<int> number = drawLayerOf(scene, e)) out.push_back(*number);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

LayerView layerView(const Layer& layer, Vec2 center, float zoom, double seconds) {
    LayerView view;
    // Parallax: the layer's view moves `parallax` times as far as the camera
    // from the anchor; drifting moves the layer (its view the other way).
    const Vec2 drift{static_cast<float>(layer.scroll.x * seconds), static_cast<float>(layer.scroll.y * seconds)};
    // A parallax of exactly 1 keeps the camera's own centre (no rounding through the anchor), so a
    // layer that only names a number, tints or sorts is drawn exactly as without a Layer item.
    // (Kept within the settings' own limits, whatever a script or a server sent.)
    const auto axis = [](float anchor, float c, float parallax, float d) {
        return (parallax == 1.0f ? c : anchor + (c - anchor) * std::clamp(parallax, -10.0f, 10.0f)) - d;
    };
    view.center = {axis(layer.anchor.x, center.x, layer.parallax.x, drift.x),
                   axis(layer.anchor.y, center.y, layer.parallax.y, drift.y)};
    // The zoom in steps: rate 0.5 shows a 4x camera's layer at 2x.
    view.zoom = layer.zoomRate == 1.0f || zoom <= 0.0f ? zoom : std::pow(zoom, std::clamp(layer.zoomRate, 0.0f, 4.0f));
    return view;
}

Vec2 toLayer(const LayerView& view, Vec2 center, float zoom, Vec2 point) {
    if (view.zoom <= 0.0f) return point;
    return view.center + (point - center) * (zoom / view.zoom);
}

Vec2 fromLayer(const LayerView& view, Vec2 center, float zoom, Vec2 point) {
    if (zoom <= 0.0f) return point;
    return center + (point - view.center) * (view.zoom / zoom);
}

namespace {

// The copies along one axis: those whose band [anchor + k * step, anchor +
// (k + 1) * step) meets [low, high], one more on each side for pictures that
// reach out of their band; at most `cap` around the middle. Only the first
// copy for numbers that make no sense (a view of no size, far out of reach).
std::pair<long, long> copyRange(float anchor, float step, float low, float high, long cap) {
    if (!(step > 0.0f) || !std::isfinite(step) || !std::isfinite(anchor) || !std::isfinite(low) ||
        !std::isfinite(high)) {
        return {0, 0};
    }
    double first = std::floor((static_cast<double>(low) - anchor) / step) - 1.0;
    double last = std::floor((static_cast<double>(high) - anchor) / step) + 1.0;
    if (!(std::abs(first) < 1e12 && std::abs(last) < 1e12)) return {0, 0};
    if (last - first + 1.0 > static_cast<double>(cap)) {
        const double middle = std::floor(((static_cast<double>(low) + high) * 0.5 - anchor) / step);
        first = middle - static_cast<double>(cap / 2);
        last = first + static_cast<double>(cap - 1);
    }
    return {static_cast<long>(first), static_cast<long>(last)};
}

} // namespace

std::vector<Vec2> layerCopies(const Layer& layer, const Rect& visible, int limit) {
    const long cap = std::max(1, limit);
    const auto [x0, x1] = copyRange(layer.anchor.x, layer.repeat.x, visible.left(), visible.right(), cap);
    const auto [y0, y1] = copyRange(layer.anchor.y, layer.repeat.y, visible.top(), visible.bottom(), cap);
    std::vector<Vec2> out;
    const long count = (x1 - x0 + 1) * (y1 - y0 + 1);
    if (count <= 0) return {Vec2{}};
    out.reserve(static_cast<std::size_t>(count));
    for (long y = y0; y <= y1; ++y) {
        for (long x = x0; x <= x1; ++x) {
            out.push_back({static_cast<float>(x) * layer.repeat.x, static_cast<float>(y) * layer.repeat.y});
        }
    }
    if (static_cast<long>(out.size()) > cap) {
        // Too many (a tiny repeat): the copies nearest the middle of the view.
        const Vec2 middle = visible.center() - layer.anchor;
        const auto far = [&](Vec2 a) {
            return (a.x - middle.x) * (a.x - middle.x) + (a.y - middle.y) * (a.y - middle.y);
        };
        std::nth_element(out.begin(), out.begin() + cap, out.end(), [&](Vec2 a, Vec2 b) { return far(a) < far(b); });
        out.resize(static_cast<std::size_t>(cap));
    }
    return out;
}

} // namespace px::scene
