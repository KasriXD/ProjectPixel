#include "px/render/SceneRenderer.hpp"

#include "px/avatar/Avatar.hpp"
#include "px/render/NormalLighting.hpp"
#include "px/scene/Colliders.hpp"
#include "px/scene/Layers.hpp"
#include "px/scene/Services.hpp"
#include "px/text/Typing.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace px::render {

using namespace px::scene;

namespace {

struct DrawItem {
    int layer = 0;
    Transform world;                  // world transform of the entity
    const Tilemap* tilemap = nullptr; // exactly one of tilemap/sprite/text is set
    const Sprite* sprite = nullptr;
    const Text* text = nullptr;
    Entity entity = kNullEntity;
    const Avatar* avatar = nullptr;
    const ParticleEmitter* emitter = nullptr;
    const Panel* panel = nullptr;
    const Bar* bar = nullptr;
    const Button* button = nullptr;
};

// Rounds a screen rectangle to whole pixels so that adjacent tiles share
// edges exactly (no seams) and pixel art stays crisp; `snap` pixels per game
// pixel (Camera2D::snap: the screen's in the smooth look).
Rect snapRect(const Rect& r, float snap = 1.0f) {
    const auto round = [snap](float v) { return std::round(v * snap) / snap; };
    const float left = round(r.left());
    const float top = round(r.top());
    return {left, top, round(r.right()) - left, round(r.bottom()) - top};
}

// The normal picture's drawing (docs/lighting.md#normal-maps): things with a
// normal map are drawn in its colours (drawNormals), everything else in
// black, which means "no normal map here" (lit fully), so it still hides
// what is behind it. Glows and darkening (add and multiply) hide nothing.
class NormalsRenderer final : public IRenderer2D {
public:
    // `marks`: where things with normal maps were drawn (screen pixels), so
    // lights are shaded only there: elsewhere shading changes nothing.
    NormalsRenderer(IRenderer2D& target, std::vector<Rect>* marks) : m_target(target), m_marks(marks) {}
    void drawNormals(const SpriteDraw& draw) {
        m_target.drawSprite(draw);
        if (m_marks == nullptr) return;
        if (draw.rotation == 0.0f) {
            m_marks->push_back(draw.dest);
        } else {
            // Turned: the square its corners stay inside, around the pivot.
            const Vec2 pivot{draw.dest.x + draw.dest.w * draw.pivot.x, draw.dest.y + draw.dest.h * draw.pivot.y};
            const float ax = std::max(draw.dest.w * draw.pivot.x, draw.dest.w * (1.0f - draw.pivot.x));
            const float ay = std::max(draw.dest.h * draw.pivot.y, draw.dest.h * (1.0f - draw.pivot.y));
            const float far = std::sqrt(ax * ax + ay * ay);
            m_marks->push_back({pivot.x - far, pivot.y - far, far * 2.0f, far * 2.0f});
        }
    }

    [[nodiscard]] TextureHandle createTexture(const assets::Image& image, assets::TextureFilter filter) override {
        return m_target.createTexture(image, filter);
    }
    void destroyTexture(TextureHandle texture) override { m_target.destroyTexture(texture); }
    [[nodiscard]] Vec2i textureSize(TextureHandle texture) const override { return m_target.textureSize(texture); }
    void beginFrame(Color) override {}
    void endFrame() override {}
    void drawSprite(const SpriteDraw& draw) override {
        if (draw.blend != BlendMode::Normal) return;
        SpriteDraw black = draw;
        black.tint = {0, 0, 0, draw.tint.a};
        m_target.drawSprite(black);
    }
    void fillRect(const Rect& rect, Color color) override { m_target.fillRect(rect, {0, 0, 0, color.a}); }
    void fillRectAdditive(const Rect&, Color) override {}
    void drawRect(const Rect& rect, Color color) override { m_target.drawRect(rect, {0, 0, 0, color.a}); }
    void drawDebugText(Vec2 position, std::string_view text, Color color) override {
        m_target.drawDebugText(position, text, {0, 0, 0, color.a});
    }
    void drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) override {
        m_target.drawDebugTextScaled(position, text, {0, 0, 0, color.a}, scale);
    }
    void drawTriangles(TextureHandle texture, std::span<const GeometryVertex> corners, BlendMode blend) override {
        if (blend != BlendMode::Normal) return;
        std::vector<GeometryVertex> black(corners.begin(), corners.end());
        for (GeometryVertex& v : black)
            v.color = {0, 0, 0, v.color.a};
        m_target.drawTriangles(texture, black, blend);
    }
    void setClip(std::optional<Rect> area) override { m_target.setClip(area); }
    [[nodiscard]] TextureHandle createMaterialTexture(Vec2i size, assets::TextureFilter filter) override {
        return m_target.createMaterialTexture(size, filter);
    }
    void updateTexture(TextureHandle texture, const assets::Image& image) override {
        m_target.updateTexture(texture, image);
    }
    [[nodiscard]] bool bakesOnGpu() const override { return m_target.bakesOnGpu(); }
    void bakeMaterial(const MaterialBake& bake) override { m_target.bakeMaterial(bake); }

private:
    IRenderer2D& m_target;
    std::vector<Rect>* m_marks = nullptr;
};

// Rows `rowFirst` to `rowLast` of the map (a layer sorted by height draws it
// a row at a time). With `normals`, its normal map for the normal picture.
void drawTilemap(const Tilemap& map, const Transform& t, const Camera2D& camera, IRenderer2D& renderer,
                 TextureCache& textures, SceneRenderStats& stats, int rowFirst = 0, int rowLast = INT_MAX,
                 NormalsRenderer* normals = nullptr) {
    if (map.width <= 0 || map.height <= 0 || map.tileSize.x <= 0.0f || map.tileSize.y <= 0.0f) return;
    // Smooth tilesets come with a border around each tile (TileSheet); a
    // normal map is laid out the same way, turned with a turned camera.
    const bool ownNormals = normals != nullptr && !map.normalMap.isNil();
    const TileSheet sheet =
        ownNormals ? textures.tiles(map.normalMap, map.tileSize, camera.turned() ? normalTurn(-camera.rotation) : 0)
                   : textures.tiles(map.tileset, map.tileSize);

    const Rect view = camera.visibleWorldRect();
    const int x0 = std::max(0, static_cast<int>(std::floor((view.left() - t.position.x) / map.tileSize.x)));
    const int y0 = std::max({0, rowFirst, static_cast<int>(std::floor((view.top() - t.position.y) / map.tileSize.y))});
    const int x1 = std::min(map.width - 1, static_cast<int>(std::floor((view.right() - t.position.x) / map.tileSize.x)));
    const int y1 = std::min(
        {map.height - 1, rowLast, static_cast<int>(std::floor((view.bottom() - t.position.y) / map.tileSize.y))});

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const int tile = map.tileAt(x, y);
            if (tile < 0) continue;
            SpriteDraw draw;
            draw.texture = sheet.texture;
            if (!sheet.missing) {
                // Tileset cells are tileSize texels times the picture's detail; see docs/project-format.md.
                draw.source = sheet.source(tile, map.tilesetColumns);
                if (draw.source.empty()) continue; // not in the picture
            }
            const Rect world{t.position.x + static_cast<float>(x) * map.tileSize.x,
                             t.position.y + static_cast<float>(y) * map.tileSize.y, map.tileSize.x, map.tileSize.y};
            if (camera.turned()) {
                // A turned camera turns every tile around its middle; tiles
                // meet exactly (no rounding to pixels, which would open gaps).
                draw.dest = camera.worldRectToScreen(world);
                draw.rotation = -camera.rotation;
            } else {
                draw.dest = snapRect(camera.worldRectToScreen(world), camera.snap);
            }
            draw.tint = map.tint;
            if (ownNormals) {
                draw.tint = {255, 255, 255, map.tint.a};
                normals->drawNormals(draw);
            } else {
                renderer.drawSprite(draw);
            }
            ++stats.tiles;
        }
    }
}

BlendMode blendModeOf(std::string_view name) {
    if (name == "add") return BlendMode::Add;
    if (name == "multiply") return BlendMode::Multiply;
    return BlendMode::Normal;
}

// With `normals`, the sprite for the normal picture (docs/lighting.md#normal-maps):
// its normal map turned as it is drawn, else its shape in black; a shader's
// changes are not seen there.
void drawSprite(const Sprite& sprite, const Transform& t, const Camera2D& camera, IRenderer2D& renderer,
                TextureCache& textures, SceneRenderStats& stats, double time, NormalsRenderer* normals = nullptr) {
    Vec2 size{sprite.size.x * std::abs(t.scale.x), sprite.size.y * std::abs(t.scale.y)};
    if (size.x <= 0.0f || size.y <= 0.0f) return;
    Vec2 pivot = sprite.pivot;

    // A shader, or the multiply blend mode (which needs colours multiplied by
    // their see-through-ness first), draws the picture its shader makes
    // (docs/shaders.md). Its margin grows the sprite on every side, around
    // the same pivot point.
    const BlendMode blend = blendModeOf(sprite.blend);
    const bool multiply = blend == BlendMode::Multiply;
    if (normals != nullptr && blend != BlendMode::Normal) return; // glows and darkening hide nothing
    Material material;
    if (normals == nullptr && (!sprite.shader.isNil() || multiply)) {
        material = textures.material(
            {sprite.texture, sprite.source, sprite.shader, sprite.shaderParams, multiply, time}, renderer);
        if (material.texture != kNoTexture) {
            ++stats.shaded;
            if (material.margin > 0) {
                const Vec2 grow{static_cast<float>(material.margin) * size.x / material.frameSize.x,
                                static_cast<float>(material.margin) * size.y / material.frameSize.y};
                pivot = {(grow.x + pivot.x * size.x) / (size.x + 2.0f * grow.x),
                         (grow.y + pivot.y * size.y) / (size.y + 2.0f * grow.y)};
                size = {size.x + 2.0f * grow.x, size.y + 2.0f * grow.y};
            }
        }
    }
    const Rect world{t.position.x - size.x * pivot.x, t.position.y - size.y * pivot.y, size.x, size.y};

    // Conservative bounds when rotated: a square covering any rotation around the pivot.
    Rect bounds = world;
    if (t.rotation != 0.0f) {
        const float r = length(size);
        bounds = {t.position.x - r, t.position.y - r, 2.0f * r, 2.0f * r};
    }
    if (!bounds.intersects(camera.visibleWorldRect())) {
        ++stats.culledSprites;
        return;
    }

    SpriteDraw draw;
    if (material.texture != kNoTexture) {
        draw.texture = material.texture;
        draw.source = material.source;
    } else {
        draw.texture = textures.get(sprite.texture);
        if (!textures.isMissing(draw.texture)) draw.source = sprite.source;
    }
    if (camera.turned()) {
        // Turned around its pivot, which the camera turns around the view's middle.
        const Vec2 at = camera.worldToScreen(t.position);
        const Vec2 drawn = size * camera.zoom;
        draw.dest = {camera.snapped(at.x) - drawn.x * pivot.x, camera.snapped(at.y) - drawn.y * pivot.y, drawn.x,
                     drawn.y};
        draw.rotation = t.rotation - camera.rotation;
    } else {
        Rect screen = camera.worldRectToScreen(world);
        screen.x = camera.snapped(screen.x);
        screen.y = camera.snapped(screen.y);
        draw.dest = screen;
        draw.rotation = t.rotation;
    }
    draw.pivot = pivot;
    draw.smoothPixels = camera.smoothPixelArt;
    draw.flipX = sprite.flipX != (t.scale.x < 0.0f);
    draw.flipY = sprite.flipY != (t.scale.y < 0.0f);
    draw.tint = sprite.tint;
    draw.blend = blend;
    if (normals != nullptr) {
        if (sprite.normalMap.isNil() || textures.isMissing(draw.texture)) {
            renderer.drawSprite(draw); // black
            return;
        }
        // The frame of the normal map: the sprite's, in its own pixels when it is another size.
        Rect frame = sprite.source;
        const TextureHandle plainNormals = textures.get(sprite.normalMap);
        if (textures.isMissing(plainNormals)) {
            renderer.drawSprite(draw);
            return;
        }
        const Vec2i pictureSize = renderer.textureSize(draw.texture);
        const Vec2i normalSize = renderer.textureSize(plainNormals);
        if (!frame.empty() && pictureSize.x > 0 && pictureSize.y > 0 && normalSize != pictureSize) {
            const float sx = static_cast<float>(normalSize.x) / static_cast<float>(pictureSize.x);
            const float sy = static_cast<float>(normalSize.y) / static_cast<float>(pictureSize.y);
            frame = {frame.x * sx, frame.y * sy, frame.w * sx, frame.h * sy};
        }
        const TextureCache::NormalPicture picture =
            textures.normalPicture(sprite.normalMap, frame, normalTurn(draw.rotation), draw.flipX, draw.flipY);
        if (picture.texture == kNoTexture) {
            renderer.drawSprite(draw);
            return;
        }
        draw.texture = picture.texture;
        draw.source = picture.source;
        draw.tint = {255, 255, 255, sprite.tint.a};
        normals->drawNormals(draw);
        ++stats.sprites;
        return;
    }
    if (multiply && material.texture != kNoTexture) {
        // Multiply lays the colour over by its see-through-ness, which the
        // shaded picture already holds; the tint's own goes in the same way.
        const auto times = [a = sprite.tint.a](std::uint8_t c) {
            return static_cast<std::uint8_t>((static_cast<unsigned>(c) * a + 127u) / 255u);
        };
        draw.tint = {times(sprite.tint.r), times(sprite.tint.g), times(sprite.tint.b), sprite.tint.a};
    } else if (multiply) {
        draw.blend = BlendMode::Normal; // without its prepared picture it would brighten see-through pixels
    }
    renderer.drawSprite(draw);
    ++stats.sprites;
}

avatar::Direction directionOf(std::string_view facing) {
    if (facing == "left") return avatar::Direction::Left;
    if (facing == "down") return avatar::Direction::Down;
    if (facing == "up") return avatar::Direction::Up;
    return avatar::Direction::Right;
}

void drawAvatar(const Avatar& a, const Transform& t, const Camera2D& camera, IRenderer2D& renderer,
                AvatarTextures& avatars, SceneRenderStats& stats) {
    const Vec2 size{static_cast<float>(avatar::kCellWidth) * std::abs(t.scale.x),
                    static_cast<float>(avatar::kCellHeight) * std::abs(t.scale.y)};
    if (size.x <= 0.0f || size.y <= 0.0f) return;
    const Vec2 centre{t.position.x + a.offset.x * std::abs(t.scale.x), t.position.y + a.offset.y * std::abs(t.scale.y)};
    const Rect world = Rect::fromCenter(centre, size);
    if (!world.intersects(camera.visibleWorldRect())) {
        ++stats.culledSprites;
        return;
    }
    const avatar::Direction direction = directionOf(a.facing);
    const int pose = std::clamp(a.pose, 0, 3);
    SpriteDraw draw;
    draw.texture = avatars.get(a.look);
    draw.source = avatar::frameRect(static_cast<avatar::Pose>(pose), direction, a.frame);
    Rect screen = camera.worldRectToScreen(world);
    screen.x = camera.snapped(screen.x);
    screen.y = camera.snapped(screen.y);
    draw.dest = screen;
    if (camera.turned()) draw.rotation = -camera.rotation; // around its middle
    draw.smoothPixels = camera.smoothPixelArt;
    draw.flipX = (direction == avatar::Direction::Left) != (t.scale.x < 0.0f);
    renderer.drawSprite(draw);
    ++stats.avatars;
}

// A layer's tint (Layer::tint): every colour drawn through it is multiplied by the tint.
class TintedRenderer final : public IRenderer2D {
public:
    TintedRenderer(IRenderer2D& target, Color tint) : m_target(target), m_tint(tint) {}

    [[nodiscard]] TextureHandle createTexture(const assets::Image& image, assets::TextureFilter filter) override {
        return m_target.createTexture(image, filter);
    }
    void destroyTexture(TextureHandle texture) override { m_target.destroyTexture(texture); }
    [[nodiscard]] Vec2i textureSize(TextureHandle texture) const override { return m_target.textureSize(texture); }
    void beginFrame(Color clearColor) override { m_target.beginFrame(clearColor); }
    void endFrame() override { m_target.endFrame(); }
    void drawSprite(const SpriteDraw& draw) override {
        SpriteDraw tinted = draw;
        tinted.tint = times(draw.tint);
        m_target.drawSprite(tinted);
    }
    void fillRect(const Rect& rect, Color color) override { m_target.fillRect(rect, times(color)); }
    void fillRectAdditive(const Rect& rect, Color color) override { m_target.fillRectAdditive(rect, times(color)); }
    void drawRect(const Rect& rect, Color color) override { m_target.drawRect(rect, times(color)); }
    void drawDebugText(Vec2 position, std::string_view text, Color color) override {
        m_target.drawDebugText(position, text, times(color));
    }
    void drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) override {
        m_target.drawDebugTextScaled(position, text, times(color), scale);
    }
    bool beginLights(Vec2 size, Color ambient, float detail) override {
        return m_target.beginLights(size, ambient, detail);
    }
    void drawLight(Vec2 centre, float radius, Color color) override { m_target.drawLight(centre, radius, color); }
    void endLights() override { m_target.endLights(); }
    [[nodiscard]] bool canLight() const override { return m_target.canLight(); }
    // Triangles drawn in a tinted layer take its tint; the light map's own calls pass through.
    void drawTriangles(TextureHandle texture, std::span<const GeometryVertex> corners, BlendMode blend) override {
        std::vector<GeometryVertex> tinted(corners.begin(), corners.end());
        for (GeometryVertex& v : tinted)
            v.color = times(v.color);
        m_target.drawTriangles(texture, tinted, blend);
    }
    bool beginLightCells(Vec2 size) override { return m_target.beginLightCells(size); }
    void endLightCells() override { m_target.endLightCells(); }
    void addLightCell(const Rect& cell, Vec2 at) override { m_target.addLightCell(cell, at); }
    [[nodiscard]] bool canShadeNormals() const override { return m_target.canShadeNormals(); }
    bool beginNormals() override { return m_target.beginNormals(); }
    void endNormals() override { m_target.endNormals(); }
    void shadeLightCell(const Rect& cell, Vec2 at, const LightShade& shade) override {
        m_target.shadeLightCell(cell, at, shade);
    }
    [[nodiscard]] bool canKeepLights() const override { return m_target.canKeepLights(); }
    void keepLights() override { m_target.keepLights(); }
    void applyLights() override { m_target.applyLights(); }
    bool beginLitLayers() override { return m_target.beginLitLayers(); }
    void endLitLayers() override { m_target.endLitLayers(); }
    void setClip(std::optional<Rect> area) override { m_target.setClip(area); }
    [[nodiscard]] TextureHandle createMaterialTexture(Vec2i size, assets::TextureFilter filter) override {
        return m_target.createMaterialTexture(size, filter);
    }
    void updateTexture(TextureHandle texture, const assets::Image& image) override {
        m_target.updateTexture(texture, image);
    }
    [[nodiscard]] bool bakesOnGpu() const override { return m_target.bakesOnGpu(); }
    void bakeMaterial(const MaterialBake& bake) override { m_target.bakeMaterial(bake); }
    bool beginEffects(Color clear) override { return m_target.beginEffects(clear); }
    void endEffects(const EffectChain& chain) override { m_target.endEffects(chain); }
    [[nodiscard]] bool canDrawEffects() const override { return m_target.canDrawEffects(); }
    [[nodiscard]] bool effectsOnGpu() const override { return m_target.effectsOnGpu(); }

private:
    // Rounded to the nearest step; white keeps a colour exactly.
    [[nodiscard]] Color times(Color c) const {
        const auto mul = [](std::uint8_t a, std::uint8_t b) {
            return static_cast<std::uint8_t>((static_cast<unsigned>(a) * b + 127u) / 255u);
        };
        return {mul(c.r, m_tint.r), mul(c.g, m_tint.g), mul(c.b, m_tint.b), mul(c.a, m_tint.a)};
    }

    IRenderer2D& m_target;
    Color m_tint;
};

// One thing drawn: an item, or one row of a tilemap on a layer sorted by height.
struct DrawOp {
    const DrawItem* item = nullptr;
    int row = -1; // -1: the whole tilemap
};

// The things on one layer, in drawing order, with the layer's settings (none: a plain layer).
struct LayerGroup {
    int number = 0;
    const LayerLook* look = nullptr;
    std::vector<DrawOp> ops;
};

bool hiddenLayer(const LayerLook* look, int number, const SceneRenderOptions& options) {
    if (look != nullptr && !look->layer.visible) return true;
    return std::find(options.hiddenLayers.begin(), options.hiddenLayers.end(), number) != options.hiddenLayers.end();
}

// Splits items sorted by layer into layers, leaving out hidden ones. A layer
// sorted by height (Layer::sortByY) draws what stands higher on the screen
// first: sprites, avatars, texts, effects and panels by their position, a
// tilemap row by row by the bottom of each row (things standing on a row's
// bottom edge are drawn over it).
std::vector<LayerGroup> groupByLayer(const Scene& scene, const std::vector<DrawItem>& items,
                                     std::span<const LayerLook> looks, const SceneRenderOptions& options) {
    std::vector<LayerGroup> groups;
    for (std::size_t i = 0; i < items.size();) {
        const int number = items[i].layer;
        std::size_t end = i;
        while (end < items.size() && items[end].layer == number)
            ++end;
        const LayerLook* look = findLayer(looks, number);
        if (!hiddenLayer(look, number, options)) {
            LayerGroup group{number, look, {}};
            if (look != nullptr && look->layer.sortByY) {
                std::vector<std::pair<float, DrawOp>> keyed;
                for (std::size_t k = i; k < end; ++k) {
                    const DrawItem& item = items[k];
                    if (const Tilemap* map = item.tilemap) {
                        for (int row = 0; row < map->height; ++row) {
                            keyed.push_back({item.world.position.y + static_cast<float>(row + 1) * map->tileSize.y,
                                             DrawOp{&item, row}});
                        }
                    } else {
                        const float y = item.sprite != nullptr || item.avatar != nullptr
                                            ? item.world.position.y
                                            : scene.worldPosition(item.entity).y;
                        keyed.push_back({y, DrawOp{&item, -1}});
                    }
                }
                std::stable_sort(keyed.begin(), keyed.end(),
                                 [](const auto& a, const auto& b) { return a.first < b.first; });
                group.ops.reserve(keyed.size());
                for (const auto& [y, op] : keyed)
                    group.ops.push_back(op);
            } else {
                group.ops.reserve(end - i);
                for (std::size_t k = i; k < end; ++k)
                    group.ops.push_back({&items[k], -1});
            }
            groups.push_back(std::move(group));
        }
        i = end;
    }
    return groups;
}

// How a camera shows a layer: its own view (parallax, zoom rate, drifting),
// and the copies of a repeating layer, each as a view moved the other way.
struct LayerCameras {
    Camera2D view;
    std::vector<Vec2> copies;
};

LayerCameras layerCameras(const LayerLook* look, const Camera2D& camera, const SceneRenderOptions& options) {
    LayerCameras out{camera, {Vec2{}}};
    if (look == nullptr || !options.layerViews) return out;
    const LayerView v = layerView(look->layer, camera.center, camera.zoom, options.layerDrift ? options.time : 0.0);
    out.view.center = v.center;
    out.view.zoom = v.zoom;
    out.copies = layerCopies(look->layer, out.view.visibleWorldRect());
    return out;
}

} // namespace

namespace {

// The cameras drawn: enabled ones in the world, in the scene's order.
std::vector<const Camera*> enabledCameras(const Scene& scene) {
    std::vector<const Camera*> out;
    const WorldFilter world(scene);
    for (const Entity e : scene.entities()) {
        if (!world.inWorld(e)) continue;
        if (const auto* cam = scene.tryGet<Camera>(e); cam != nullptr && cam->enabled) out.push_back(cam);
    }
    return out;
}

} // namespace

Camera2D cameraFrom(const Camera& cam, Vec2 screen, float viewZoom, float shake) {
    Camera2D camera;
    // Its area in whole game pixels, so cameras side by side meet exactly.
    const float x0 = std::round(cam.area.x * screen.x);
    const float y0 = std::round(cam.area.y * screen.y);
    const float x1 = std::round((cam.area.x + cam.area.w) * screen.x);
    const float y1 = std::round((cam.area.y + cam.area.h) * screen.y);
    camera.offset = {x0, y0};
    camera.viewport = {std::max(1.0f, x1 - x0), std::max(1.0f, y1 - y0)};
    camera.center = cam.position + cam.shakeOffset * shake;
    camera.zoom = cam.zoom * viewZoom;
    camera.rotation = cam.rotation + cam.shakeTurn * shake;
    camera.background = cam.background;
    camera.border = cam.border;
    camera.borderWidth = cam.borderWidth;
    return camera;
}

Camera2D cameraForScene(const Scene& scene, Vec2 viewport, float viewZoom, float shake) {
    const auto cameras = enabledCameras(scene);
    if (cameras.empty()) {
        Camera2D camera;
        camera.viewport = viewport;
        return camera;
    }
    return cameraFrom(*cameras.front(), viewport, viewZoom, shake);
}

std::vector<Camera2D> camerasForScene(const Scene& scene, Vec2 screen, float viewZoom, float shake) {
    auto cameras = enabledCameras(scene);
    std::stable_sort(cameras.begin(), cameras.end(),
                     [](const Camera* a, const Camera* b) { return a->order < b->order; });
    std::vector<Camera2D> out;
    out.reserve(std::max<std::size_t>(1, cameras.size()));
    for (const Camera* cam : cameras)
        out.push_back(cameraFrom(*cam, screen, viewZoom, shake));
    if (out.empty()) {
        Camera2D camera;
        camera.viewport = screen;
        out.push_back(camera);
    }
    return out;
}

TextPlacement placeText(const Scene& scene, Entity entity, const Text& text, const TextLayout& layout,
                        const Camera2D& camera, const SceneRenderOptions& options) {
    const float scale = text.scale > 0.0f ? text.scale : 1.0f;
    const Vec2 anchor = anchorFactor(text.anchor);
    TextPlacement p;
    Vec2 point;
    if (text.screen) {
        const bool whole = options.screenArea.w <= 0.0f || options.screenArea.h <= 0.0f;
        const Rect area = whole ? Rect{0, 0, camera.viewport.x, camera.viewport.y} : options.screenArea;
        const float areaScale = whole ? 1.0f : options.screenScale;
        p.pixelScale = scale * areaScale;
        const auto* t = scene.tryGet<Transform>(entity);
        point = Vec2{area.x + anchor.x * area.w, area.y + anchor.y * area.h} +
                (t != nullptr ? t->position : Vec2{}) * areaScale;
    } else {
        p.pixelScale = scale * camera.zoom;
        point = camera.worldToScreen(scene.worldPosition(entity));
    }
    p.topLeft = point - Vec2{anchor.x * layout.size.x, anchor.y * layout.size.y} * p.pixelScale;
    return p;
}

namespace {

// Screen texts inside a player's character are that player's HUD.
bool shownTo(const Scene& scene, Entity e, int viewer) {
    if (viewer == 0) return true;
    for (Entity at = e; !at.isNull(); at = scene.parent(at)) {
        if (const auto* p = scene.tryGet<Player>(at)) return p->owner == viewer;
    }
    return true;
}

void outline(IRenderer2D& renderer, const Rect& r, Color color, float width) {
    if (color.a == 0 || width <= 0.0f) return;
    const float w = std::min({width, r.w * 0.5f, r.h * 0.5f});
    renderer.fillRect({r.x, r.y, r.w, w}, color);
    renderer.fillRect({r.x, r.bottom() - w, r.w, w}, color);
    renderer.fillRect({r.x, r.y + w, w, r.h - 2.0f * w}, color);
    renderer.fillRect({r.right() - w, r.y + w, w, r.h - 2.0f * w}, color);
}

Rect snapBox(Rect r, float snap) {
    const auto round = [snap](float v) { return std::round(v * snap) / snap; };
    const float left = round(r.x);
    const float top = round(r.y);
    return {left, top, std::max(1.0f, round(r.right()) - left), std::max(1.0f, round(r.bottom()) - top)};
}

Color dim(Color c) { return {static_cast<std::uint8_t>(c.r / 2 + 40), static_cast<std::uint8_t>(c.g / 2 + 40),
                             static_cast<std::uint8_t>(c.b / 2 + 40), c.a}; }

void drawUi(const Scene& scene, const DrawItem& item, const Camera2D& camera, IRenderer2D& renderer,
            TextureCache& textures, const SceneRenderOptions& options, SceneRenderStats& stats) {
    if (const Panel* panel = item.panel) {
        const Rect box = snapBox(
            placeBox(scene, item.entity, panel->size, panel->anchor, panel->screen, {}, camera, options), camera.snap);
        if (!box.intersects(camera.area())) return;
        if (!panel->texture.isNil()) {
            SpriteDraw draw;
            draw.texture = textures.get(panel->texture);
            if (!textures.isMissing(draw.texture)) draw.source = panel->source;
            draw.dest = box;
            draw.tint = panel->color;
            renderer.drawSprite(draw);
        } else if (panel->color.a > 0) {
            renderer.fillRect(box, panel->color);
        }
        const float scale = panel->screen ? (options.screenArea.w > 0.0f ? options.screenScale : 1.0f) : camera.zoom;
        outline(renderer, box, panel->borderColor, std::max(1.0f, std::round(panel->borderWidth * scale)));
        ++stats.sprites;
    } else if (const Bar* bar = item.bar) {
        const Rect box =
            snapBox(placeBox(scene, item.entity, bar->size, bar->anchor, bar->screen, bar->offset, camera, options),
                    camera.snap);
        if (!box.intersects(camera.area())) return;
        const float full = bar->max > 0.0f ? std::clamp(bar->value / bar->max, 0.0f, 1.0f) : 0.0f;
        if (bar->backColor.a > 0) renderer.fillRect(box, bar->backColor);
        Rect fill = box;
        if (bar->direction == "left") {
            fill.w = std::round(box.w * full);
            fill.x = box.right() - fill.w;
        } else if (bar->direction == "up") {
            fill.h = std::round(box.h * full);
            fill.y = box.bottom() - fill.h;
        } else if (bar->direction == "down") {
            fill.h = std::round(box.h * full);
        } else {
            fill.w = std::round(box.w * full);
        }
        if (fill.w > 0.0f && fill.h > 0.0f) renderer.fillRect(fill, bar->fillColor);
        outline(renderer, box, bar->borderColor, 1.0f);
        ++stats.sprites;
    } else if (const Button* button = item.button) {
        const Rect box =
            snapBox(placeBox(scene, item.entity, button->size, button->anchor, true, {}, camera, options), camera.snap);
        const bool over = options.pointer && box.contains(*options.pointer);
        Color color = button->color;
        if (!button->enabled) {
            color = dim(color);
        } else if (over && options.pointerDown) {
            color = button->pressedColor;
        } else if (over) {
            color = button->hoverColor;
        }
        renderer.fillRect(box, color);
        const float scale = options.screenArea.w > 0.0f ? options.screenScale : 1.0f;
        outline(renderer, box, button->borderColor, std::max(1.0f, std::round(scale)));
        if (options.fonts != nullptr && !button->label.empty()) {
            Text label;
            label.text = button->label;
            label.scale = button->textScale;
            label.color = button->enabled ? button->textColor : dim(button->textColor);
            label.align = "center";
            const LoadedFont font = options.fonts->get({});
            const TextLayout layout = layoutText(*font.data, label);
            const float px = button->textScale * scale;
            const Vec2 at{camera.snapped(box.x + (box.w - layout.size.x * px) * 0.5f),
                          camera.snapped(box.y + (box.h - layout.size.y * px) * 0.5f +
                                         (over && options.pointerDown ? px : 0.0f))};
            drawTextLayout(renderer, font, layout, label, at, px, camera.snap);
        }
        ++stats.sprites;
    }
}

static_assert(static_cast<double>(scene::kTypingNotStarted) == text::kTypingNotStarted &&
                  static_cast<double>(scene::kTypingSkipped) == text::kTypingSkipped,
              "Text::typingStart's special values are the typing timeline's");

void drawText(const Scene& scene, const DrawItem& item, const Camera2D& camera, IRenderer2D& renderer,
              const SceneRenderOptions& options, SceneRenderStats& stats) {
    const Text& text = *item.text;
    // Outline fonts are drawn at the screen pixels a font pixel covers (the
    // same scale placeText works out), so they stay sharp at any size.
    const float scale = text.scale > 0.0f ? text.scale : 1.0f;
    const bool whole = options.screenArea.w <= 0.0f || options.screenArea.h <= 0.0f;
    const float pixelScale = text.screen ? scale * (whole ? 1.0f : options.screenScale) : scale * camera.zoom;
    // Rich text (docs/text.md#rich-text): read with its tags, icons found in the game.
    std::optional<text::RichText> rich;
    if (text.richText) rich = text::parseRichText(text.text);
    const text::Direction direction = render::directionOf(text.direction);
    const LoadedFont font = rich ? options.fonts->get(text.font, text.size, pixelScale, *rich, direction)
                                 : options.fonts->get(text.font, text.size, pixelScale, text.text, direction);
    TextLayoutOptions layoutOptions = textLayoutOptions(text);
    if (rich) {
        layoutOptions.rich = &*rich;
        layoutOptions.icon = [&](const text::IconRef& ref) { return options.fonts->icon(ref, options.tilesets); };
    }
    const TextLayout layout = layoutText(*font.data, text.text, layoutOptions);
    const TextPlacement at = placeText(scene, item.entity, text, layout, camera, options);
    const Rect box{at.topLeft.x, at.topLeft.y, layout.size.x * at.pixelScale, layout.size.y * at.pixelScale};
    const Rect area = camera.area();
    if (box.right() < area.x || box.bottom() < area.y || box.left() > area.right() || box.top() > area.bottom()) {
        return;
    }
    // Waving and shaking letters, and typing out (docs/text.md#text-effects).
    TextMotion motion;
    motion.time = options.time;
    if (text.typingSpeed > 0.0f && (options.gameTime || options.typingPreview)) {
        const text::TypingTimeline timeline =
            text::typingTimeline(rich ? *rich : text::plainRichText(text.text), text.typingSpeed);
        const double start = options.typingPreview ? 0.0 : static_cast<double>(text.typingStart);
        const double now = options.typingPreview ? *options.typingPreview : *options.gameTime;
        motion.shown = text::typingProgress(timeline, text.typingSpeed, start, now).shown;
        options.fonts->noteTextMotion();
    } else if (!layout.effects.empty()) {
        options.fonts->noteTextMotion();
    }
    drawTextLayout(renderer, font, layout, text, at.topLeft, at.pixelScale, camera.snap, motion);
    ++stats.texts;
}

} // namespace

Rect placeBox(const Scene& scene, Entity entity, Vec2 size, std::string_view anchorName, bool screen, Vec2 offset,
              const Camera2D& camera, const SceneRenderOptions& options) {
    const Vec2 anchor = anchorFactor(anchorName);
    Vec2 point;
    float scale = 1.0f;
    if (screen) {
        const bool whole = options.screenArea.w <= 0.0f || options.screenArea.h <= 0.0f;
        const Rect area = whole ? Rect{0, 0, camera.viewport.x, camera.viewport.y} : options.screenArea;
        scale = whole ? 1.0f : options.screenScale;
        const auto* t = scene.tryGet<Transform>(entity);
        point = Vec2{area.x + anchor.x * area.w, area.y + anchor.y * area.h} +
                ((t != nullptr ? t->position : Vec2{}) + offset) * scale;
    } else {
        scale = camera.zoom;
        point = camera.worldToScreen(scene.worldPosition(entity) + offset);
    }
    const Vec2 scaled = size * scale;
    return {point.x - anchor.x * scaled.x, point.y - anchor.y * scaled.y, scaled.x, scaled.y};
}

std::string buttonActionAt(const Scene& scene, const Camera2D& camera, Vec2 point, const SceneRenderOptions& options) {
    const Button* best = nullptr;
    const WorldFilter world(scene, options.screenItems);
    for (const Entity e : scene.entities()) {
        if (!world.inWorld(e)) continue;
        const auto* b = scene.tryGet<Button>(e);
        if (b == nullptr || !b->visible || !b->enabled || b->action.empty() || scene.tryGet<Transform>(e) == nullptr) continue;
        if (!shownTo(scene, e, options.viewer)) continue;
        const Rect box = placeBox(scene, e, b->size, b->anchor, true, {}, camera, options);
        if (!box.contains(point)) continue;
        if (best == nullptr || b->layer >= best->layer) best = b;
    }
    return best != nullptr ? best->action : std::string();
}

namespace {

// How bright a flickering light is now: wobbling quickly, a little differently for each light.
float flickerOf(const Light& light, const Guid& id, double time) {
    if (light.flicker <= 0.0f) return 1.0f;
    const double phase = static_cast<double>(id.low() % 1000) * 0.0137;
    const double t = time + phase;
    const double wave = 0.5 * std::sin(t * 9.1) + 0.3 * std::sin(t * 23.7 + 1.3) + 0.2 * std::sin(t * 4.3 + 2.1);
    return static_cast<float>(1.0 - light.flicker * 0.35 * (0.5 + 0.5 * wave));
}

} // namespace

namespace {

constexpr float kDegrees = 3.14159265358979323846f / 180.0f;

Vec2 turn(Vec2 v, float degrees) {
    if (degrees == 0.0f) return v;
    const float s = std::sin(degrees * kDegrees);
    const float c = std::cos(degrees * kDegrees);
    return {c * v.x - s * v.y, s * v.x + c * v.y};
}

// A layer's view when it is not the world's own (parallax, zoom rate,
// drifting or repeating): lights and shadow casters meet only on the same one.
const LayerLook* ownView(const LayerLook* look, const SceneRenderOptions& options) {
    if (look == nullptr || !options.layerViews) return nullptr;
    const Layer& l = look->layer;
    const bool plain = l.parallax == Vec2{1.0f, 1.0f} && l.zoomRate == 1.0f && l.scroll == Vec2{} && l.repeat == Vec2{};
    return plain ? nullptr : look;
}

// Whether the entity faces left: its sprite flipped one way (or its scale turned over).
bool facesLeft(const Scene& scene, Entity e, const Transform& world) {
    const auto* sprite = scene.tryGet<Sprite>(e);
    return (sprite != nullptr && sprite->flipX) != (world.scale.x < 0.0f);
}

// Outlines of a tilemap's solid tiles in tiles (neighbours joined; slopes as
// triangles of their own), kept by what the tiles are.
std::vector<Outline> makeTileOutlines(const Tilemap& map, const project::Tileset* tileset) {
    const auto collision = [&](int tile) {
        if (tile < 0) return project::TileCollision::None;
        return tileset != nullptr ? tileset->info(tile).collision : project::TileCollision::Solid;
    };
    std::vector<Outline> out = gridOutlines(map.width, map.height, [&](int x, int y) {
        return collision(map.tileAt(x, y)) == project::TileCollision::Solid;
    });
    for (int y = 0; y < map.height; ++y) {
        for (int x = 0; x < map.width; ++x) {
            const project::TileCollision c = collision(map.tileAt(x, y));
            const auto fx = static_cast<float>(x);
            const auto fy = static_cast<float>(y);
            if (c == project::TileCollision::SlopeUpRight) {
                out.push_back({{fx + 1.0f, fy}, {fx + 1.0f, fy + 1.0f}, {fx, fy + 1.0f}});
            } else if (c == project::TileCollision::SlopeUpLeft) {
                out.push_back({{fx, fy}, {fx + 1.0f, fy + 1.0f}, {fx, fy + 1.0f}});
            }
        }
    }
    return out;
}

const std::vector<Outline>& tileOutlines(const Tilemap& map, const project::Tileset* tileset, TextureCache* textures,
                                         std::vector<Outline>& scratch) {
    if (textures == nullptr) {
        scratch = makeTileOutlines(map, tileset);
        return scratch;
    }
    // Kept by the tiles themselves (FNV-1a over them) and the tileset.
    std::uint64_t key = 1469598103934665603ULL;
    const auto mix = [&key](std::uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            key ^= (v >> (i * 8)) & 0xFFu;
            key *= 1099511628211ULL;
        }
    };
    mix(static_cast<std::uint64_t>(map.width));
    mix(static_cast<std::uint64_t>(map.height));
    mix(reinterpret_cast<std::uintptr_t>(tileset));
    for (const int tile : map.tiles)
        mix(static_cast<std::uint64_t>(static_cast<std::int64_t>(tile)));
    if (const auto* kept = textures->keptOutlines(key)) return *kept;
    return textures->keepOutlines(key, makeTileOutlines(map, tileset));
}

// The world's outline of a sprite's picture as drawn: (u, v) from 0 to 1 across it.
struct Placed {
    Vec2 position{};
    Vec2 size{};
    Vec2 pivot{};
    float rotation = 0.0f;
    bool flipX = false;
    bool flipY = false;
    [[nodiscard]] Vec2 at(Vec2 uv) const {
        const float u = flipX ? 1.0f - uv.x : uv.x;
        const float v = flipY ? 1.0f - uv.y : uv.y;
        return position + turn({(u - pivot.x) * size.x, (v - pivot.y) * size.y}, rotation);
    }
};

Placed placeSprite(const Sprite& sprite, const Transform& t, Vec2 offset) {
    Placed p;
    p.position = t.position + turn(offset, t.rotation);
    p.size = {sprite.size.x * std::abs(t.scale.x), sprite.size.y * std::abs(t.scale.y)};
    p.pivot = sprite.pivot;
    p.rotation = t.rotation;
    p.flipX = sprite.flipX != (t.scale.x < 0.0f);
    p.flipY = sprite.flipY != (t.scale.y < 0.0f);
    return p;
}

} // namespace

std::vector<Outline> shadowOutlines(const Scene& scene, Entity e, TextureCache* textures,
                                    const project::TilesetLibrary* tilesets) {
    std::vector<Outline> out;
    const auto* caster = scene.tryGet<ShadowCaster>(e);
    if (caster == nullptr || scene.tryGet<Transform>(e) == nullptr) return out;
    const Transform t = scene.worldTransform(e);
    const auto* sprite = scene.tryGet<Sprite>(e);
    if (caster->shape == "tiles") {
        const auto* map = scene.tryGet<Tilemap>(e);
        if (map == nullptr || map->tileSize.x <= 0.0f || map->tileSize.y <= 0.0f) return out;
        // Tilemaps are where they are, not turned or scaled (as for collisions).
        const project::Tileset* tileset =
            tilesets != nullptr ? tilesets->forTexture(map->tileset, map->tileSize) : nullptr;
        std::vector<Outline> scratch;
        const std::vector<Outline>& cells = tileOutlines(*map, tileset, textures, scratch);
        const Vec2 origin = scene.worldPosition(e) + caster->offset;
        out.reserve(cells.size());
        for (const Outline& loop : cells) {
            Outline world;
            world.reserve(loop.size());
            for (const Vec2 p : loop)
                world.push_back(origin + Vec2{p.x * map->tileSize.x, p.y * map->tileSize.y});
            out.push_back(std::move(world));
        }
        return out;
    }
    if (caster->shape == "picture" && sprite != nullptr && textures != nullptr) {
        const Placed placed = placeSprite(*sprite, t, caster->offset);
        const bool mirrored = placed.flipX != placed.flipY;
        for (const Outline& loop : textures->pictureOutlines(sprite->texture, sprite->source)) {
            Outline world;
            world.reserve(loop.size());
            for (const Vec2 uv : loop)
                world.push_back(placed.at(uv));
            if (mirrored) std::reverse(world.begin(), world.end()); // still clockwise on the screen
            out.push_back(std::move(world));
        }
        return out;
    }
    // A box or a circle: its own size, else the sprite's, else that of its colliders.
    std::optional<Rect> collider;
    if (sprite == nullptr && caster->shape == "circle") {
        for (const ColliderPiece& p : collidersOf(scene, e)) {
            const Rect r = physics::boundsOf(p.shape);
            collider = collider ? unite(*collider, r) : r;
        }
    }
    const Vec2 scale{std::abs(t.scale.x), std::abs(t.scale.y)};
    const bool circle = caster->shape == "circle";
    const bool ownSize = circle ? caster->size.x > 0.0f : caster->size.x > 0.0f && caster->size.y > 0.0f;
    if (circle) {
        float across = 16.0f;
        if (ownSize) {
            across = caster->size.x * scale.x;
        } else if (sprite != nullptr) {
            across = sprite->size.x * scale.x;
        } else if (collider) {
            across = collider->w;
        }
        Vec2 centre = t.position + turn(caster->offset, t.rotation);
        if (!ownSize && sprite != nullptr) {
            centre = placeSprite(*sprite, t, caster->offset).at({0.5f, 0.5f});
        } else if (!ownSize && collider) {
            centre = collider->center() + caster->offset;
        }
        const float r = across * 0.5f;
        if (r <= 0.0f) return out;
        const int sides = std::clamp(static_cast<int>(std::lround(3.14159265f * across / 4.0f)), 12, 48);
        Outline loop;
        loop.reserve(static_cast<std::size_t>(sides));
        for (int i = 0; i < sides; ++i) {
            const float a = 2.0f * 3.14159265358979323846f * static_cast<float>(i) / static_cast<float>(sides);
            loop.push_back(centre + Vec2{std::cos(a) * r, std::sin(a) * r});
        }
        out.push_back(std::move(loop));
        return out;
    }
    Outline box;
    if (ownSize) {
        const Vec2 centre = t.position + turn(caster->offset, t.rotation);
        const Vec2 h{caster->size.x * scale.x * 0.5f, caster->size.y * scale.y * 0.5f};
        for (const Vec2 corner : {Vec2{-h.x, -h.y}, Vec2{h.x, -h.y}, Vec2{h.x, h.y}, Vec2{-h.x, h.y}}) {
            box.push_back(centre + turn(corner, t.rotation));
        }
    } else if (sprite != nullptr) {
        Placed placed = placeSprite(*sprite, t, caster->offset);
        placed.flipX = false; // a box is the same box flipped
        placed.flipY = false;
        for (const Vec2 uv : {Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{1.0f, 1.0f}, Vec2{0.0f, 1.0f}}) {
            box.push_back(placed.at(uv));
        }
    } else {
        // Its colliders as they are; a small box if there are none.
        for (ColliderOutline& line : colliderOutlines(scene, e)) {
            Outline loop = std::move(line.points);
            for (Vec2& p : loop)
                p += caster->offset;
            const float area = outlineArea(loop);
            if (area < 0.0f) std::reverse(loop.begin(), loop.end()); // clockwise on the screen
            if (area != 0.0f) out.push_back(std::move(loop));
        }
        if (!out.empty()) return out;
        const Rect r = Rect::fromCenter(t.position + caster->offset, {16.0f, 16.0f});
        box = {{r.x, r.y}, {r.right(), r.y}, {r.right(), r.bottom()}, {r.x, r.bottom()}};
    }
    if (outlineArea(box) == 0.0f) return out;
    out.push_back(std::move(box));
    return out;
}

namespace {

// A shadow caster as the lights see it this frame.
struct CasterInWorld {
    Entity entity = kNullEntity;
    const ShadowCaster* caster = nullptr;
    std::vector<Outline> outlines; // world units
    Rect bounds{};
    const LayerLook* look = nullptr; // its layer's settings (nullptr: none)
    const LayerLook* view = nullptr; // its layer's own view (nullptr: the world's)
};

// A light drawn in a cell of its own, with its shape and shadows.
struct LightInCell {
    Rect area{};   // on the light map (whole pixels)
    Vec2 centre{}; // on the light map
    float radius = 0.0f;
    Color color{};
    int passes = 1;
    bool sun = false;
    TextureHandle picture = kNoTexture;
    ShadowTriangles shadows;
    std::vector<SpriteDraw> selfShadows; // pictures darkened over it
    Vec2 cell{};                         // where in the cells' picture
    std::optional<LightShade> shade;     // normal maps shade it (docs/lighting.md#normal-maps)
    std::vector<Rect> shadeParts;        // ... in these parts of its area (on the light map)
};

// Squares of the light map where something with a normal map was drawn:
// only there can shading change a light (elsewhere its factor is exactly 1).
class NormalMarks {
public:
    static constexpr int kSquare = 16; // light-map pixels

    NormalMarks(Vec2 mapSize, const std::vector<Rect>& drawn, float detail)
        : m_across(std::max(1, static_cast<int>(std::ceil(mapSize.x / kSquare)))),
          m_down(std::max(1, static_cast<int>(std::ceil(mapSize.y / kSquare)))),
          m_marked(static_cast<std::size_t>(m_across) * static_cast<std::size_t>(m_down), false) {
        for (const Rect& r : drawn) {
            // A pixel more all round: filtered pictures reach a little past their rectangles.
            const int x0 = std::max(0, static_cast<int>(std::floor((r.x * detail - 1.0f) / kSquare)));
            const int y0 = std::max(0, static_cast<int>(std::floor((r.y * detail - 1.0f) / kSquare)));
            const int x1 = std::min(m_across - 1, static_cast<int>(std::floor((r.right() * detail + 1.0f) / kSquare)));
            const int y1 = std::min(m_down - 1, static_cast<int>(std::floor((r.bottom() * detail + 1.0f) / kSquare)));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x)
                    m_marked[static_cast<std::size_t>(y * m_across + x)] = true;
            }
        }
    }

    // The parts of `area` (whole light-map pixels) over marked squares: runs
    // of squares along each row of them, joined with the rows below when
    // they line up.
    [[nodiscard]] std::vector<Rect> parts(const Rect& area) const {
        std::vector<Rect> out;
        if (area.empty()) return out;
        const int x0 = std::max(0, static_cast<int>(std::floor(area.x / kSquare)));
        const int y0 = std::max(0, static_cast<int>(std::floor(area.y / kSquare)));
        const int x1 = std::min(m_across - 1, static_cast<int>(std::floor((area.right() - 1.0f) / kSquare)));
        const int y1 = std::min(m_down - 1, static_cast<int>(std::floor((area.bottom() - 1.0f) / kSquare)));
        std::vector<Rect> above; // the runs of the row before, still growing down
        for (int y = y0; y <= y1; ++y) {
            std::vector<Rect> row;
            for (int x = x0; x <= x1; ++x) {
                if (!m_marked[static_cast<std::size_t>(y * m_across + x)]) continue;
                int end = x;
                while (end + 1 <= x1 && m_marked[static_cast<std::size_t>(y * m_across + end + 1)])
                    ++end;
                const float left = std::max(area.x, static_cast<float>(x * kSquare));
                const float right = std::min(area.right(), static_cast<float>((end + 1) * kSquare));
                const float top = std::max(area.y, static_cast<float>(y * kSquare));
                const float bottom = std::min(area.bottom(), static_cast<float>((y + 1) * kSquare));
                if (right > left && bottom > top) row.push_back({left, top, right - left, bottom - top});
                x = end;
            }
            std::vector<Rect> next;
            for (Rect& r : row) {
                const auto same = std::find_if(above.begin(), above.end(), [&](const Rect& a) {
                    return a.x == r.x && a.w == r.w && a.bottom() == r.y;
                });
                if (same != above.end()) {
                    r = {same->x, same->y, same->w, r.bottom() - same->y};
                    above.erase(same);
                }
                next.push_back(r);
            }
            for (const Rect& a : above)
                out.push_back(a); // ended
            above = std::move(next);
        }
        for (const Rect& a : above)
            out.push_back(a);
        return out;
    }

private:
    int m_across;
    int m_down;
    std::vector<bool> m_marked;
};

void drawLightPlainly(IRenderer2D& renderer, const LightInCell& light, TextureHandle picture) {
    for (int i = 0; i < light.passes; ++i) {
        if (light.sun) {
            renderer.fillRectAdditive(light.area, light.color);
        } else if (picture == kNoTexture) {
            renderer.drawLight(light.centre, light.radius, light.color);
        } else {
            SpriteDraw d;
            d.texture = picture;
            d.dest = Rect::fromCenter(light.centre, {light.radius * 2.0f, light.radius * 2.0f});
            d.tint = light.color;
            d.blend = BlendMode::Add;
            renderer.drawSprite(d);
        }
    }
}

// Lays the cells out in rows inside pictures of at most kCells across and
// down, and draws each picture's lights with their shadows, then adds them
// into the light map.
void drawLightCells(IRenderer2D& renderer, TextureCache& textures, std::vector<LightInCell>& lights) {
    constexpr float kCells = 2048.0f;
    std::size_t begin = 0;
    while (begin < lights.size()) {
        float x = 0.0f;
        float y = 0.0f;
        float row = 0.0f;
        Vec2 size{};
        std::size_t end = begin;
        for (; end < lights.size(); ++end) {
            const Rect& a = lights[end].area;
            const float across = std::max(kCells, a.w);
            if (x > 0.0f && x + a.w > across) {
                x = 0.0f;
                y += row;
                row = 0.0f;
            }
            if (end > begin && y + a.h > std::max(kCells, a.h)) break;
            lights[end].cell = {x, y};
            x += a.w;
            row = std::max(row, a.h);
            size = {std::max(size.x, x), std::max(size.y, y + row)};
        }
        if (!renderer.beginLightCells(size)) {
            for (std::size_t i = begin; i < end; ++i) {
                drawLightPlainly(renderer, lights[i], lights[i].picture);
            }
            begin = end;
            continue;
        }
        const TextureHandle penumbra = textures.penumbra();
        TextureHandle tintedPenumbra = kNoTexture;
        std::vector<GeometryVertex> moved;
        for (std::size_t i = begin; i < end; ++i) {
            const LightInCell& light = lights[i];
            const Vec2 shift = light.cell - light.area.position();
            const Rect cell{light.cell.x, light.cell.y, light.area.w, light.area.h};
            renderer.setClip(cell);
            for (int p = 0; p < light.passes; ++p) {
                if (light.sun) {
                    renderer.fillRectAdditive(cell, light.color);
                } else {
                    SpriteDraw d;
                    d.texture = light.picture;
                    d.dest = Rect::fromCenter(light.centre + shift, {light.radius * 2.0f, light.radius * 2.0f});
                    d.tint = light.color;
                    d.blend = BlendMode::Add;
                    renderer.drawSprite(d);
                }
            }
            const auto draw = [&](const std::vector<GeometryVertex>& corners, TextureHandle texture, BlendMode blend) {
                if (corners.empty()) return;
                moved = corners;
                for (GeometryVertex& v : moved)
                    v.position += shift;
                renderer.drawTriangles(texture, moved, blend);
            };
            draw(light.shadows.solid, kNoTexture, BlendMode::Normal);
            draw(light.shadows.soft, penumbra, BlendMode::Normal);
            // Coloured shadows (light through coloured glass) multiply it.
            if (!light.shadows.tintedSoft.empty() && tintedPenumbra == kNoTexture) {
                tintedPenumbra = textures.tintedPenumbra();
            }
            draw(light.shadows.tintedSolid, kNoTexture, BlendMode::Multiply);
            draw(light.shadows.tintedSoft, tintedPenumbra, BlendMode::Multiply);
            for (SpriteDraw d : light.selfShadows) {
                d.dest.x += shift.x;
                d.dest.y += shift.y;
                renderer.drawSprite(d);
            }
            // Then by the way each pixel faces (normal maps), where something has one.
            if (light.shade) {
                for (const Rect& part : light.shadeParts) {
                    LightShade shade = *light.shade;
                    const Vec2 from = part.position() - light.area.position();
                    if (!shade.sun) shade.at -= from;
                    renderer.shadeLightCell({cell.x + from.x, cell.y + from.y, part.w, part.h}, part.position(), shade);
                }
            }
            renderer.setClip(std::nullopt);
        }
        renderer.endLightCells();
        for (std::size_t i = begin; i < end; ++i) {
            renderer.addLightCell({lights[i].cell.x, lights[i].cell.y, lights[i].area.w, lights[i].area.h},
                                  lights[i].area.position());
        }
        begin = end;
    }
}

// A sprite's plain picture where drawSprite puts it (its shader's picture
// aside), for a shadow caster darkened in a light (selfShadow).
std::optional<SpriteDraw> spriteShape(const Sprite& sprite, const Transform& t, const Camera2D& camera,
                                      TextureCache& textures) {
    const Vec2 size{sprite.size.x * std::abs(t.scale.x), sprite.size.y * std::abs(t.scale.y)};
    if (size.x <= 0.0f || size.y <= 0.0f) return std::nullopt;
    SpriteDraw draw;
    draw.texture = textures.get(sprite.texture);
    if (!textures.isMissing(draw.texture)) draw.source = sprite.source;
    if (camera.turned()) {
        const Vec2 at = camera.worldToScreen(t.position);
        const Vec2 drawn = size * camera.zoom;
        draw.dest = {camera.snapped(at.x) - drawn.x * sprite.pivot.x, camera.snapped(at.y) - drawn.y * sprite.pivot.y,
                     drawn.x, drawn.y};
        draw.rotation = t.rotation - camera.rotation;
    } else {
        const Rect world{t.position.x - size.x * sprite.pivot.x, t.position.y - size.y * sprite.pivot.y, size.x,
                         size.y};
        Rect screen = camera.worldRectToScreen(world);
        screen.x = camera.snapped(screen.x);
        screen.y = camera.snapped(screen.y);
        draw.dest = screen;
        draw.rotation = t.rotation;
    }
    draw.pivot = sprite.pivot;
    draw.smoothPixels = camera.smoothPixelArt;
    draw.flipX = sprite.flipX != (t.scale.x < 0.0f);
    draw.flipY = sprite.flipY != (t.scale.y < 0.0f);
    return draw;
}

// The darkness of the scene's Lighting, else nullptr.
const Lighting* sceneLighting(const Scene& scene) {
    const WorldFilter world(scene);
    const Lighting* lighting = scene.tryGet<Lighting>(findService(scene, ServiceKind::Atmosphere));
    for (const Entity e : scene.entities()) {
        if (lighting != nullptr) break;
        if (!world.inWorld(e)) continue;
        lighting = scene.tryGet<Lighting>(e);
    }
    return lighting != nullptr && lighting->enabled ? lighting : nullptr;
}

// A camera that draws `detail` times larger: what it shows lands at `detail`
// times its place (the light map's pixels, docs/lighting.md#detail), snapped
// to the same game pixels.
Camera2D detailedCamera(const Camera2D& camera, float detail) {
    Camera2D c = camera;
    c.zoom *= detail;
    c.viewport = camera.viewport * detail;
    c.offset = camera.offset * detail;
    c.snap = camera.snap / detail;
    return c;
}

// The light map's pixels a game pixel: the Lighting's detail, at most the
// screen's pixels (rounded up) and 4096 light pixels a side.
float lightDetail(const Lighting& lighting, Vec2 area, const SceneRenderOptions& options) {
    float detail = static_cast<float>(std::clamp(lighting.detail, 1, 4));
    if (options.screenPixels > 0.0f) detail = std::min(detail, std::max(1.0f, std::ceil(options.screenPixels - 0.01f)));
    while (detail > 1.0f && (area.x * detail > 4096.0f || area.y * detail > 4096.0f))
        detail -= 1.0f;
    return detail;
}

// Light-map pixels a scene shades by normal maps at most: the same on every
// renderer of a device, so both draw the same picture (the classic renderer
// works them out on the processor).
std::uint64_t normalShadePixels() {
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
    return 1u << 20;
#else
    return 1u << 23;
#endif
}

// Builds the light map (and lays it over the drawing unless `keep`). False
// when the scene is not dark. `normals` draws the world for the normal
// picture when something in it has a normal map.
bool lightScene(const Scene& scene, const Camera2D& camera, IRenderer2D& renderer, TextureCache* textures,
                const SceneRenderOptions& options, SceneRenderStats& stats, bool keep,
                const std::function<void(IRenderer2D&, std::vector<Rect>&)>* normals) {
    const Lighting* lighting = sceneLighting(scene);
    if (lighting == nullptr) return false;
    // The light map reaches the view's far corner (a camera in part of the
    // screen: its area is clipped, docs/cameras.md), `detail` light pixels a
    // game pixel: everything below is in its pixels.
    const Vec2 gameSize = camera.offset + camera.viewport;
    const float detail = lightDetail(*lighting, gameSize, options);
    if (!renderer.beginLights(gameSize, lighting->ambient, detail)) return false;
    stats.lit = true;
    stats.lightDetail = static_cast<int>(detail);
    const Camera2D lightCamera = detailedCamera(camera, detail);
    const Vec2 mapSize = gameSize * detail;
    // The normal picture (docs/lighting.md#normal-maps): the world again, in game pixels.
    bool shadeNormals = false;
    std::vector<Rect> normalsDrawn;
    if (normals != nullptr && *normals && textures != nullptr && renderer.canShadeNormals() &&
        renderer.beginNormals()) {
        (*normals)(renderer, normalsDrawn);
        renderer.endNormals();
        shadeNormals = !normalsDrawn.empty();
    }
    const NormalMarks marks(mapSize, normalsDrawn, detail);
    std::uint64_t shadeLeft = normalShadePixels();
    const WorldFilter world(scene);
    const std::vector<LayerLook> looks = layerLooks(scene);
    const Rect screenArea = [&] {
        const Rect a = lightCamera.area();
        const float x0 = std::max(0.0f, std::floor(a.x));
        const float y0 = std::max(0.0f, std::floor(a.y));
        const float x1 = std::min(std::ceil(mapSize.x), std::ceil(a.right()));
        const float y1 = std::min(std::ceil(mapSize.y), std::ceil(a.bottom()));
        return Rect{x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
    }();

    // What stops light (docs/lighting.md#shadow-casters).
    std::vector<CasterInWorld> casters;
    if (textures != nullptr) {
        for (const Entity e : scene.entities()) {
            const auto* caster = scene.tryGet<ShadowCaster>(e);
            if (caster == nullptr || !caster->enabled || caster->opacity <= 0.0f || !world.inWorld(e)) continue;
            const std::optional<int> number = drawLayerOf(scene, e);
            const LayerLook* look = number ? findLayer(looks, *number) : nullptr;
            if (number && hiddenLayer(look, *number, options)) continue;
            CasterInWorld c;
            c.entity = e;
            c.caster = caster;
            c.outlines = shadowOutlines(scene, e, textures, options.tilesets);
            if (c.outlines.empty()) continue;
            c.look = look;
            c.view = ownView(look, options);
            float x0 = c.outlines[0][0].x;
            float y0 = c.outlines[0][0].y;
            float x1 = x0;
            float y1 = y0;
            for (const Outline& o : c.outlines) {
                for (const Vec2 p : o) {
                    x0 = std::min(x0, p.x);
                    y0 = std::min(y0, p.y);
                    x1 = std::max(x1, p.x);
                    y1 = std::max(y1, p.y);
                }
            }
            c.bounds = {x0, y0, x1 - x0, y1 - y0};
            casters.push_back(std::move(c));
        }
    }

    std::vector<LightInCell> inCells;
    std::vector<Outline> onScreen;
    for (const Entity e : scene.entities()) {
        const auto* light = scene.tryGet<Light>(e);
        if (light == nullptr || !light->enabled || light->intensity <= 0.0f) continue;
        const bool sun = light->kind == "sun";
        if (!sun && light->radius <= 0.0f) continue;
        if (!world.inWorld(e)) continue;
        if (scene.tryGet<Transform>(e) == nullptr) continue;
        // A light on a sprite, tilemap, text or effect moves with its layer
        // (docs/layers.md); one on its own is in the plain world.
        const std::optional<int> number = drawLayerOf(scene, e);
        const LayerLook* look = number ? findLayer(looks, *number) : nullptr;
        if (number && hiddenLayer(look, *number, options)) continue;
        LayerCameras views = layerCameras(look, camera, options);
        views.view = detailedCamera(views.view, detail);
        const Transform placed = scene.worldTransform(e);
        const Vec2 centre = placed.position + light->offset;
        const auto* info = scene.tryGet<EntityInfo>(e);
        const float strength = light->intensity * flickerOf(*light, info != nullptr ? info->id : Guid{}, options.time);
        // Strengths over 1: the same light again (the map adds up).
        const int passes = std::clamp(static_cast<int>(std::ceil(strength)), 1, 8);
        Color c = light->color;
        c.a = static_cast<std::uint8_t>(std::clamp(std::lround(255.0f * strength / static_cast<float>(passes)), 0L, 255L));
        // Its shape: a softer or harder edge, bands (the plain light needs no picture of its own).
        const bool plainPicture = light->softness >= 1.0f && light->steps <= 0;
        const TextureHandle picture =
            textures == nullptr || plainPicture ? kNoTexture : textures->lightPicture(light->softness, light->steps);
        // The way it points, as the light map sees it (turned and mirrored with the entity).
        float degrees = light->angle + placed.rotation;
        if (facesLeft(scene, e, placed)) degrees = 180.0f - degrees;
        const LayerLook* view = ownView(look, options);
        bool drawn = false;
        for (const Vec2 copy : views.copies) {
            const Rect reach = sun ? views.view.visibleWorldRect()
                                   : Rect::fromCenter(centre + copy, {light->radius * 2.0f, light->radius * 2.0f});
            if (!reach.intersects(views.view.visibleWorldRect())) continue;
            drawn = true;
            LightInCell run;
            run.sun = sun;
            run.centre = views.view.worldToScreen(centre + copy);
            run.radius = light->radius * views.view.zoom;
            run.color = c;
            run.passes = passes;
            run.picture = picture;
            const Vec2 ahead = views.view.worldToScreen(centre + copy + turn({1.0f, 0.0f}, degrees)) - run.centre;
            const float screenDegrees = std::atan2(ahead.y, ahead.x) / kDegrees;
            // The part of the light map it reaches, in whole pixels.
            Rect area = screenArea;
            if (!sun) {
                const Rect r = Rect::fromCenter(run.centre, {run.radius * 2.0f, run.radius * 2.0f});
                const float x0 = std::max(area.x, std::floor(r.x) - 1.0f);
                const float y0 = std::max(area.y, std::floor(r.y) - 1.0f);
                const float x1 = std::min(area.right(), std::ceil(r.right()) + 1.0f);
                const float y1 = std::min(area.bottom(), std::ceil(r.bottom()) + 1.0f);
                area = {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
            }
            run.area = area;
            if (textures != nullptr && !area.empty()) {
                if (!sun && light->cone < 360.0f) {
                    coneShadow(run.centre, screenDegrees, light->cone, light->coneSoftness, area, run.shadows);
                }
                if (light->shadows && !casters.empty()) {
                    ShadowLight from;
                    if (sun) {
                        from.direction = ahead / std::max(length(ahead), 1e-6f);
                        from.size = std::max(light->size, 0.0f) * 0.5f * kDegrees;
                    } else {
                        from.position = run.centre;
                        from.size = std::max(light->size, 0.0f) * views.view.zoom;
                    }
                    for (const CasterInWorld& caster : casters) {
                        if (caster.view != view) continue;
                        const Camera2D& casterView = view != nullptr ? views.view : lightCamera;
                        const std::vector<Vec2> casterCopies =
                            view != nullptr ? views.copies : std::vector<Vec2>{Vec2{}};
                        for (const Vec2 at : casterCopies) {
                            const Rect bounds{caster.bounds.x + at.x, caster.bounds.y + at.y, caster.bounds.w,
                                              caster.bounds.h};
                            // Things beyond the light's reach cast no shadow in it (the sun reaches everything).
                            if (!sun && !bounds.intersects(reach)) continue;
                            onScreen.clear();
                            for (const Outline& o : caster.outlines) {
                                Outline s;
                                s.reserve(o.size());
                                for (const Vec2 p : o)
                                    s.push_back(casterView.worldToScreen(p + at));
                                onScreen.push_back(std::move(s));
                            }
                            ShadowShape shape;
                            shape.outlines = &onScreen;
                            shape.opacity = caster.caster->opacity;
                            shape.length = light->shadowLength * caster.caster->height * views.view.zoom;
                            shape.color = caster.caster->color;
                            castShadow(from, shape, area, run.shadows);
                            if (!caster.caster->selfShadow) continue;
                            // Its own picture (or shape) darkened in this light too.
                            const Color dark{0, 0, 0,
                                             static_cast<std::uint8_t>(std::lround(caster.caster->opacity * 255.0f))};
                            const auto* sprite = scene.tryGet<Sprite>(caster.entity);
                            const auto* map = scene.tryGet<Tilemap>(caster.entity);
                            if (caster.caster->shape == "tiles" && map != nullptr) {
                                // Each solid tile (a slope: its triangle) within the light.
                                for (const Outline& o : onScreen) {
                                    if (o.size() == 3) fillOutline(o, caster.caster->opacity, area, run.shadows);
                                }
                                const project::Tileset* tileset =
                                    options.tilesets != nullptr
                                        ? options.tilesets->forTexture(map->tileset, map->tileSize)
                                        : nullptr;
                                const Vec2 origin = scene.worldPosition(caster.entity) + caster.caster->offset + at;
                                const Rect local{(reach.x - origin.x) / map->tileSize.x,
                                                 (reach.y - origin.y) / map->tileSize.y, reach.w / map->tileSize.x,
                                                 reach.h / map->tileSize.y};
                                const int tx0 = std::max(0, static_cast<int>(std::floor(local.x)));
                                const int ty0 = std::max(0, static_cast<int>(std::floor(local.y)));
                                const int tx1 = std::min(map->width - 1, static_cast<int>(std::floor(local.right())));
                                const int ty1 = std::min(map->height - 1, static_cast<int>(std::floor(local.bottom())));
                                for (int ty = ty0; ty <= ty1; ++ty) {
                                    for (int tx = tx0; tx <= tx1; ++tx) {
                                        const int tile = map->tileAt(tx, ty);
                                        if (tile < 0) continue;
                                        if (tileset != nullptr &&
                                            tileset->info(tile).collision != project::TileCollision::Solid) {
                                            continue;
                                        }
                                        const Vec2 p{origin.x + static_cast<float>(tx) * map->tileSize.x,
                                                     origin.y + static_cast<float>(ty) * map->tileSize.y};
                                        const Outline cellOutline{
                                            casterView.worldToScreen(p),
                                            casterView.worldToScreen(p + Vec2{map->tileSize.x, 0.0f}),
                                            casterView.worldToScreen(p + map->tileSize),
                                            casterView.worldToScreen(p + Vec2{0.0f, map->tileSize.y})};
                                        fillOutline(cellOutline, caster.caster->opacity, area, run.shadows);
                                    }
                                }
                            } else if (sprite != nullptr && sprite->visible) {
                                // Its picture, in black, where it is drawn.
                                Transform t = scene.worldTransform(caster.entity);
                                t.position += at;
                                if (auto d = spriteShape(*sprite, t, casterView, *textures)) {
                                    d->tint = dark;
                                    run.selfShadows.push_back(*d);
                                }
                            } else {
                                for (const Outline& o : onScreen)
                                    fillOutline(o, caster.caster->opacity, area, run.shadows);
                            }
                        }
                    }
                }
            }
            // Normal maps: every light is shaded in a cell, while the scene's share lasts.
            std::vector<Rect> parts = shadeNormals ? marks.parts(area) : std::vector<Rect>{};
            if (!parts.empty()) {
                std::uint64_t pixels = 0;
                for (const Rect& p : parts)
                    pixels += static_cast<std::uint64_t>(p.w) * static_cast<std::uint64_t>(p.h);
                if (pixels <= shadeLeft) {
                    run.shadeParts = std::move(parts);
                    shadeLeft -= pixels;
                    if (sun) {
                        run.shade = sunShade(ahead, light->elevation);
                    } else {
                        LightShade shade;
                        shade.at = run.centre - area.position();
                        shade.height = std::max(light->height, 0.0f) * views.view.zoom;
                        run.shade = shade;
                    }
                    ++stats.normalLights;
                }
            }
            if (run.shadows.empty() && run.selfShadows.empty() && !run.shade) {
                drawLightPlainly(renderer, run, picture);
            } else if (!area.empty()) {
                if (run.picture == kNoTexture) run.picture = textures->lightPicture(1.0f, 0);
                inCells.push_back(std::move(run));
            }
        }
        if (drawn) ++stats.lights;
    }
    if (!inCells.empty()) drawLightCells(renderer, *textures, inCells);
    if (keep) {
        renderer.keepLights();
    } else {
        renderer.endLights();
    }
    return true;
}

} // namespace

void drawLighting(const Scene& scene, const Camera2D& camera, IRenderer2D& renderer, const SceneRenderOptions& options,
                  SceneRenderStats& stats, TextureCache* textures) {
    (void)lightScene(scene, camera, renderer, textures, options, stats, false, nullptr);
}

EffectChain effectChain(const Scene& scene, TextureCache& textures, bool coverScreen, double time, float gamePixel) {
    EffectChain chain;
    chain.time = static_cast<float>(time);
    chain.gamePixel = gamePixel;
    const Entity service = findService(scene, ServiceKind::ScreenEffects);
    if (service.isNull()) return chain;
    for (const Entity e : scene.children(service)) {
        if (!effectEnabled(scene, e) || effectCoversScreen(scene, e) != coverScreen) continue;
        ScreenEffect effect;
        if (const auto* glow = scene.tryGet<Glow>(e)) {
            effect.kind = EffectKind::Glow;
            effect.threshold = glow->threshold;
            effect.strength = glow->strength;
            effect.radius = glow->radius;
            effect.tint = glow->tint;
        } else if (const auto* grade = scene.tryGet<ColorGrade>(e)) {
            effect.kind = EffectKind::ColorGrade;
            effect.brightness = grade->brightness;
            effect.contrast = grade->contrast;
            effect.saturation = grade->saturation;
            effect.hue = grade->hue;
            effect.warmth = grade->warmth;
            effect.tint = grade->tint;
            effect.amount = grade->amount;
            if (!grade->lookup.isNil()) {
                const TextureCache::LookupPicture table = textures.colorLookup(grade->lookup);
                if (table.size >= 2) {
                    effect.lookup = table.texture;
                    effect.lookupImage = table.image;
                    effect.lookupSize = table.size;
                }
            }
        } else if (const auto* blur = scene.tryGet<Blur>(e)) {
            effect.kind = EffectKind::Blur;
            effect.radius = blur->radius;
        } else if (const auto* bend = scene.tryGet<Distortion>(e)) {
            effect.kind = EffectKind::Distortion;
            effect.distortion = bend->kind == "ripple" ? DistortionKind::Ripple
                                : bend->kind == "heat" ? DistortionKind::Heat
                                : bend->kind == "lens" ? DistortionKind::Lens
                                                       : DistortionKind::Wave;
            effect.amount = bend->amount;
            effect.size = bend->size;
            effect.speed = bend->speed;
            effect.centre = bend->centre;
        } else if (const auto* retro = scene.tryGet<RetroScreen>(e)) {
            effect.kind = EffectKind::Retro;
            effect.scanlines = retro->scanlines;
            effect.lineSize = retro->lineSize;
            effect.curve = retro->curve;
            effect.vignette = retro->vignette;
            effect.fringe = retro->fringe;
            effect.grille = retro->grille;
            effect.noise = retro->noise;
            effect.flicker = retro->flicker;
            effect.colors = retro->colors;
        } else if (const auto* shader = scene.tryGet<ScreenShader>(e)) {
            if (shader->shader.isNil()) continue;
            auto program = textures.shader(shader->shader);
            if (program == nullptr) continue; // a problem, logged once
            if (program->margin != 0) {
                // A margin means nothing on the whole screen.
                auto copy = std::make_shared<shading::Program>(*program);
                copy->margin = 0;
                program = std::move(copy);
            }
            effect.kind = EffectKind::Shader;
            effect.params = shading::paramValues(*program, shader->shaderParams);
            effect.program = std::move(program);
        } else {
            continue;
        }
        chain.effects.push_back(std::move(effect));
        if (static_cast<int>(chain.effects.size()) >= kMaxEffectsInChain) break;
    }
    return chain;
}

SceneRenderStats renderScene(const Scene& scene, const Camera2D& camera, IRenderer2D& renderer,
                             TextureCache& textures, const SceneRenderOptions& options) {
    return renderScene(scene, std::span<const Camera2D>(&camera, 1), camera.offset + camera.viewport, renderer,
                       textures, options);
}

SceneRenderStats renderScene(const Scene& scene, std::span<const Camera2D> cameras, Vec2 screenSize,
                             IRenderer2D& renderer, TextureCache& textures, const SceneRenderOptions& options) {
    textures.beginScene();
    if (options.fonts != nullptr) options.fonts->beginScene();
    std::vector<DrawItem> items;
    std::vector<DrawItem> overlay; // world UI: above the world and its darkness, below the screen
    std::vector<DrawItem> screen;
    items.reserve(scene.entityCount());
    // Only the world is drawn (and the screen asked for): not what Shared, Server Scripts and Server Vault hold.
    const WorldFilter world(scene, options.screenItems);
    for (const Entity e : scene.entities()) {
        if (!world.inWorld(e)) continue;
        const auto* map = scene.tryGet<Tilemap>(e);
        if (map != nullptr && scene.tryGet<Transform>(e) != nullptr) {
            items.push_back({map->layer, scene.worldTransform(e), map, nullptr, nullptr, e});
        }
    }
    for (const Entity e : scene.entities()) {
        if (!world.inWorld(e)) continue;
        const auto* sprite = scene.tryGet<Sprite>(e);
        if (sprite != nullptr && sprite->visible && scene.tryGet<Transform>(e) != nullptr) {
            items.push_back({sprite->layer, scene.worldTransform(e), nullptr, sprite, nullptr, e});
        }
        if (const auto* a = options.avatars != nullptr ? scene.tryGet<Avatar>(e) : nullptr;
            a != nullptr && a->visible && scene.tryGet<Transform>(e) != nullptr) {
            DrawItem item{a->layer, scene.worldTransform(e), nullptr, nullptr, nullptr, e};
            item.avatar = a;
            items.push_back(item);
        }
        if (scene.tryGet<Transform>(e) != nullptr) {
            // Game UI: on the screen with the screen texts, or in the world by layer.
            if (const auto* panel = scene.tryGet<Panel>(e); panel != nullptr && panel->visible) {
                DrawItem item{panel->layer, {}, nullptr, nullptr, nullptr, e};
                item.panel = panel;
                if (!panel->screen) {
                    overlay.push_back(item);
                } else if (options.screenTexts && shownTo(scene, e, options.viewer)) {
                    screen.push_back(item);
                }
            }
            if (const auto* bar = scene.tryGet<Bar>(e); bar != nullptr && bar->visible) {
                DrawItem item{bar->layer, {}, nullptr, nullptr, nullptr, e};
                item.bar = bar;
                if (!bar->screen) {
                    overlay.push_back(item);
                } else if (options.screenTexts && shownTo(scene, e, options.viewer)) {
                    screen.push_back(item);
                }
            }
            if (const auto* button = scene.tryGet<Button>(e);
                button != nullptr && button->visible && options.screenTexts && shownTo(scene, e, options.viewer)) {
                DrawItem item{button->layer, {}, nullptr, nullptr, nullptr, e};
                item.button = button;
                screen.push_back(item);
            }
        }
        if (const auto* emitter = options.particles != nullptr ? scene.tryGet<ParticleEmitter>(e) : nullptr) {
            DrawItem item{emitter->layer, {}, nullptr, nullptr, nullptr, e};
            item.emitter = emitter;
            items.push_back(item);
        }
        const auto* text = options.fonts != nullptr ? scene.tryGet<Text>(e) : nullptr;
        if (text == nullptr || !text->visible || text->text.empty() || scene.tryGet<Transform>(e) == nullptr) continue;
        if (text->screen) {
            if (options.screenTexts && shownTo(scene, e, options.viewer)) {
                screen.push_back({text->layer, {}, nullptr, nullptr, text, e});
            }
        } else {
            items.push_back({text->layer, {}, nullptr, nullptr, text, e});
        }
    }
    const auto byLayer = [](const DrawItem& a, const DrawItem& b) { return a.layer < b.layer; };
    std::stable_sort(items.begin(), items.end(), byLayer);
    std::stable_sort(screen.begin(), screen.end(), byLayer);
    std::stable_sort(overlay.begin(), overlay.end(), byLayer);
    // The world's layers with their settings from the Layers service (docs/layers.md).
    const std::vector<LayerLook> looks = layerLooks(scene);
    const std::vector<LayerGroup> groups = groupByLayer(scene, items, looks, options);
    const std::vector<LayerGroup> overlayGroups = groupByLayer(scene, overlay, looks, options);

    SceneRenderStats stats;
    // Screen effects (docs/screen-effects.md): the world is drawn into a
    // picture of its own and worked out with the world's effects; those that
    // cover the screen take the screen items too, after them.
    EffectChain worldEffects;
    EffectChain screenEffects;
    if (options.effects && renderer.canDrawEffects()) {
        worldEffects = effectChain(scene, textures, false, options.time, options.effectScale);
        screenEffects = effectChain(scene, textures, true, options.time, options.effectScale);
    }
    const Color background = scene.settings().backgroundColor;
    const bool outerEffects = !screenEffects.effects.empty() && renderer.beginEffects(background);
    const bool innerEffects = !worldEffects.effects.empty() && renderer.beginEffects(background);
    const auto drawOp = [&](const DrawOp& op, const Camera2D& camera, IRenderer2D& target, NormalsRenderer* normals) {
        const DrawItem& item = *op.item;
        if (item.tilemap != nullptr) {
            if (op.row < 0) {
                drawTilemap(*item.tilemap, item.world, camera, target, textures, stats, 0, INT_MAX, normals);
            } else {
                drawTilemap(*item.tilemap, item.world, camera, target, textures, stats, op.row, op.row, normals);
            }
        } else if (item.sprite != nullptr) {
            drawSprite(*item.sprite, item.world, camera, target, textures, stats, options.time, normals);
        } else if (item.text != nullptr) {
            drawText(scene, item, camera, target, options, stats);
        } else if (item.avatar != nullptr) {
            drawAvatar(*item.avatar, item.world, camera, target, *options.avatars, stats);
        } else if (item.emitter != nullptr) {
            options.particles->draw(scene, item.entity, *item.emitter, camera, target, textures);
            ++stats.particles;
        } else {
            drawUi(scene, item, camera, target, textures, options, stats);
        }
    };
    // Each layer through its own view of the camera, once per copy when it
    // repeats, in its tint; for the normal picture (`normals`) untinted.
    const auto drawGroupsTo = [&](std::span<const LayerGroup> list, const Camera2D& camera, IRenderer2D& base,
                                  NormalsRenderer* normals) {
        for (const LayerGroup& group : list) {
            // Layers the darkness does not cover are not lit: nothing for the normal picture.
            if (normals != nullptr && group.look != nullptr && !group.look->layer.lit) continue;
            const LayerCameras views = layerCameras(group.look, camera, options);
            const bool tinted = normals == nullptr && group.look != nullptr && group.look->layer.tint != colors::white;
            TintedRenderer tint(base, tinted ? group.look->layer.tint : colors::white);
            IRenderer2D& target = tinted ? static_cast<IRenderer2D&>(tint) : base;
            for (const Vec2 copy : views.copies) {
                Camera2D view = views.view;
                view.center = views.view.center - copy;
                for (const DrawOp& op : group.ops)
                    drawOp(op, view, target, normals);
            }
        }
    };
    const auto drawGroups = [&](std::span<const LayerGroup> list, const Camera2D& camera) {
        drawGroupsTo(list, camera, renderer, nullptr);
    };
    // Normal maps (docs/lighting.md#normal-maps): when something in the world
    // has one, the lit layers are drawn again for the normal picture.
    const bool anyNormals = options.lighting && std::any_of(items.begin(), items.end(), [](const DrawItem& item) {
                                return (item.sprite != nullptr && !item.sprite->normalMap.isNil()) ||
                                       (item.tilemap != nullptr && !item.tilemap->normalMap.isNil());
                            });

    // Each camera draws the world in its area, by its order (docs/cameras.md).
    for (const Camera2D& camera : cameras) {
        std::function<void(IRenderer2D&, std::vector<Rect>&)> normalsDrawing;
        if (anyNormals) {
            normalsDrawing = [&](IRenderer2D& target, std::vector<Rect>& marks) {
                NormalsRenderer normals(target, &marks);
                drawGroupsTo(groups, camera, normals, &normals);
            };
        }
        const bool whole = camera.offset == Vec2{} && camera.viewport == screenSize;
        if (!whole) renderer.setClip(camera.area());
        if (camera.background.a > 0) renderer.fillRect(camera.area(), camera.background);
        // Layers the darkness does not cover (docs/lighting.md#layers-the-darkness-does-not-cover):
        // the light map is made first and laid over the lit layers only.
        const auto unlitGroup = [](const LayerGroup& g) { return g.look != nullptr && !g.look->layer.lit; };
        const bool unlitLayers =
            options.lighting && renderer.canKeepLights() && std::any_of(groups.begin(), groups.end(), unlitGroup);
        if (unlitLayers && lightScene(scene, camera, renderer, &textures, options, stats, true, &normalsDrawing)) {
            const std::span<const LayerGroup> all(groups);
            // Where the run of lit (or unlit) layers starting at `from` ends.
            const auto runEnd = [&](std::size_t from) {
                const bool unlit = unlitGroup(all[from]);
                while (from < all.size() && unlitGroup(all[from]) == unlit)
                    ++from;
                return from;
            };
            // The lit layers below the first unlit one are lit where they are.
            std::size_t i = unlitGroup(all.front()) ? 0 : runEnd(0);
            drawGroups(all.first(i), camera);
            renderer.applyLights();
            while (i < all.size()) {
                const std::size_t end = runEnd(i);
                if (unlitGroup(all[i])) {
                    drawGroups(all.subspan(i, end - i), camera);
                } else {
                    // Lit layers over an unlit one: lit in a picture of their own, then laid over it.
                    const bool apart = renderer.beginLitLayers();
                    drawGroups(all.subspan(i, end - i), camera);
                    if (apart) renderer.endLitLayers();
                }
                i = end;
            }
        } else {
            drawGroups(groups, camera);
            if (options.lighting) {
                (void)lightScene(scene, camera, renderer, &textures, options, stats, false, &normalsDrawing);
            }
        }
        drawGroups(overlayGroups, camera);
        if (camera.border.a > 0 && camera.borderWidth > 0.0f) {
            // Its frame, inside the area: top, bottom, left, right.
            const Rect a = camera.area();
            const float w = std::min({camera.borderWidth, a.w * 0.5f, a.h * 0.5f});
            renderer.fillRect({a.x, a.y, a.w, w}, camera.border);
            renderer.fillRect({a.x, a.bottom() - w, a.w, w}, camera.border);
            renderer.fillRect({a.x, a.y + w, w, a.h - 2.0f * w}, camera.border);
            renderer.fillRect({a.right() - w, a.y + w, w, a.h - 2.0f * w}, camera.border);
        }
        if (!whole) renderer.setClip(std::nullopt);
    }
    if (innerEffects) {
        renderer.endEffects(worldEffects);
        stats.effects += static_cast<int>(worldEffects.effects.size());
    }
    // The screen, once, over all of it.
    Camera2D screenCamera = cameras.empty() ? Camera2D{} : cameras.front();
    screenCamera.offset = {};
    screenCamera.viewport = screenSize;
    screenCamera.rotation = 0.0f;
    for (const DrawItem& item : screen) {
        if (item.text != nullptr) {
            drawText(scene, item, screenCamera, renderer, options, stats);
        } else {
            drawUi(scene, item, screenCamera, renderer, textures, options, stats);
        }
    }
    if (outerEffects) {
        renderer.endEffects(screenEffects);
        stats.effects += static_cast<int>(screenEffects.effects.size());
    }
    return stats;
}

namespace {

// A 1-pixel outline of corners in the world through the camera: its sides as thin
// turned strips of a white square.
void outline(IRenderer2D& renderer, const Camera2D& camera, std::span<const Vec2> corners, Color color,
             TextureHandle white) {
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const Vec2 a = camera.worldToScreen(corners[i]);
        const Vec2 b = camera.worldToScreen(corners[(i + 1) % corners.size()]);
        const float along = length(b - a);
        if (along <= 0.0f) continue;
        SpriteDraw side;
        side.texture = white;
        side.tint = color;
        side.dest = Rect::fromCenter((a + b) * 0.5f, {along, 1.0f});
        side.rotation = angleOf(b.x - a.x, b.y - a.y);
        renderer.drawSprite(side);
    }
}

} // namespace

void renderCollisionOverlay(const Scene& scene, const Camera2D& camera, IRenderer2D& renderer, TextureCache* textures) {
    const Rect view = camera.visibleWorldRect();
    const Color tileColor{80, 140, 255, 255};
    const Color solidColor{60, 230, 90, 255};
    const Color triggerColor{255, 220, 40, 255};
    if (camera.turned() && textures == nullptr) return;
    // Lines that go another way than a box's are drawn with a white square.
    const TextureHandle white = textures != nullptr ? textures->white() : kNoTexture;
    const auto outlineOf = [&](const Rect& world, Color color) {
        if (camera.turned()) {
            const Vec2 corners[4] = {{world.left(), world.top()},
                                     {world.right(), world.top()},
                                     {world.right(), world.bottom()},
                                     {world.left(), world.bottom()}};
            outline(renderer, camera, corners, color, white);
        } else {
            renderer.drawRect(snapRect(camera.worldRectToScreen(world)), color);
        }
    };

    const WorldFilter inWorld(scene);
    for (const Entity e : scene.entities()) {
        if (scene.tryGet<Transform>(e) == nullptr || !inWorld.inWorld(e)) continue;
        const Vec2 position = scene.worldPosition(e);
        if (const auto* map = scene.tryGet<Tilemap>(e); map && map->solid) {
            for (int y = 0; y < map->height; ++y) {
                for (int x = 0; x < map->width; ++x) {
                    if (map->tileAt(x, y) < 0) continue;
                    const Rect world{position.x + static_cast<float>(x) * map->tileSize.x,
                                     position.y + static_cast<float>(y) * map->tileSize.y, map->tileSize.x,
                                     map->tileSize.y};
                    if (world.intersects(view)) outlineOf(world, tileColor);
                }
            }
        }
        for (const ColliderOutline& line : colliderOutlines(scene, e)) {
            const Color color = line.isTrigger ? triggerColor : solidColor;
            if (line.box) {
                if (line.box->intersects(view)) outlineOf(*line.box, color);
            } else if (white != kNoTexture && boundsAround(line.points).intersects(view)) {
                outline(renderer, camera, line.points, color, white);
                if (line.middle) outline(renderer, camera, std::array{line.points.front(), *line.middle}, color, white);
            }
        }
    }
}

} // namespace px::render
