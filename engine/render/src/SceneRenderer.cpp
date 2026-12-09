#include "px/render/SceneRenderer.hpp"

#include "px/avatar/Avatar.hpp"
#include "px/scene/Layers.hpp"
#include "px/scene/Services.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <vector>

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

// Rows `rowFirst` to `rowLast` of the map (a layer sorted by height draws it a row at a time).
void drawTilemap(const Tilemap& map, const Transform& t, const Camera2D& camera, IRenderer2D& renderer,
                 TextureCache& textures, SceneRenderStats& stats, int rowFirst = 0, int rowLast = INT_MAX) {
    if (map.width <= 0 || map.height <= 0 || map.tileSize.x <= 0.0f || map.tileSize.y <= 0.0f) return;
    // Smooth tilesets come with a border around each tile (TileSheet).
    const TileSheet sheet = textures.tiles(map.tileset, map.tileSize);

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
            renderer.drawSprite(draw);
            ++stats.tiles;
        }
    }
}

BlendMode blendModeOf(std::string_view name) {
    if (name == "add") return BlendMode::Add;
    if (name == "multiply") return BlendMode::Multiply;
    return BlendMode::Normal;
}

void drawSprite(const Sprite& sprite, const Transform& t, const Camera2D& camera, IRenderer2D& renderer,
                TextureCache& textures, SceneRenderStats& stats, double time) {
    Vec2 size{sprite.size.x * std::abs(t.scale.x), sprite.size.y * std::abs(t.scale.y)};
    if (size.x <= 0.0f || size.y <= 0.0f) return;
    Vec2 pivot = sprite.pivot;

    // A shader, or the multiply blend mode (which needs colours multiplied by
    // their see-through-ness first), draws the picture its shader makes
    // (docs/shaders.md). Its margin grows the sprite on every side, around
    // the same pivot point.
    const BlendMode blend = blendModeOf(sprite.blend);
    const bool multiply = blend == BlendMode::Multiply;
    Material material;
    if (!sprite.shader.isNil() || multiply) {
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
    bool beginLights(Vec2 size, Color ambient) override { return m_target.beginLights(size, ambient); }
    void drawLight(Vec2 centre, float radius, Color color) override { m_target.drawLight(centre, radius, color); }
    void endLights() override { m_target.endLights(); }
    [[nodiscard]] bool canLight() const override { return m_target.canLight(); }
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

void drawText(const Scene& scene, const DrawItem& item, const Camera2D& camera, IRenderer2D& renderer,
              const SceneRenderOptions& options, SceneRenderStats& stats) {
    const Text& text = *item.text;
    const LoadedFont font = options.fonts->get(text.font);
    const TextLayout layout = layoutText(*font.data, text);
    const TextPlacement at = placeText(scene, item.entity, text, layout, camera, options);
    const Rect box{at.topLeft.x, at.topLeft.y, layout.size.x * at.pixelScale, layout.size.y * at.pixelScale};
    const Rect area = camera.area();
    if (box.right() < area.x || box.bottom() < area.y || box.left() > area.right() || box.top() > area.bottom()) {
        return;
    }
    drawTextLayout(renderer, font, layout, text, at.topLeft, at.pixelScale, camera.snap);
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

void drawLighting(const Scene& scene, const Camera2D& camera, IRenderer2D& renderer, const SceneRenderOptions& options,
                  SceneRenderStats& stats) {
    // The Atmosphere's darkness, else the first in the world.
    const WorldFilter world(scene);
    const Lighting* lighting = scene.tryGet<Lighting>(findService(scene, ServiceKind::Atmosphere));
    for (const Entity e : scene.entities()) {
        if (lighting != nullptr) break;
        if (!world.inWorld(e)) continue;
        lighting = scene.tryGet<Lighting>(e);
    }
    if (lighting == nullptr || !lighting->enabled) return;
    // The light map reaches the view's far corner (a camera in part of the
    // screen: its area is clipped, docs/cameras.md).
    if (!renderer.beginLights(camera.offset + camera.viewport, lighting->ambient)) return;
    stats.lit = true;
    const std::vector<LayerLook> looks = layerLooks(scene);
    for (const Entity e : scene.entities()) {
        const auto* light = scene.tryGet<Light>(e);
        if (light == nullptr || !light->enabled || light->radius <= 0.0f || light->intensity <= 0.0f) continue;
        if (!world.inWorld(e)) continue;
        if (scene.tryGet<Transform>(e) == nullptr) continue;
        // A light on a sprite, tilemap, text or effect moves with its layer
        // (docs/layers.md); one on its own is in the plain world.
        const std::optional<int> number = drawLayerOf(scene, e);
        const LayerLook* look = number ? findLayer(looks, *number) : nullptr;
        if (number && hiddenLayer(look, *number, options)) continue;
        const LayerCameras views = layerCameras(look, camera, options);
        const Vec2 centre = scene.worldPosition(e) + light->offset;
        const auto* info = scene.tryGet<EntityInfo>(e);
        const float strength = light->intensity * flickerOf(*light, info != nullptr ? info->id : Guid{}, options.time);
        // Strengths over 1: the same light again (the map adds up).
        const int passes = std::clamp(static_cast<int>(std::ceil(strength)), 1, 8);
        Color c = light->color;
        c.a = static_cast<std::uint8_t>(std::clamp(std::lround(255.0f * strength / static_cast<float>(passes)), 0L, 255L));
        bool drawn = false;
        for (const Vec2 copy : views.copies) {
            const Rect reach = Rect::fromCenter(centre + copy, {light->radius * 2.0f, light->radius * 2.0f});
            if (!reach.intersects(views.view.visibleWorldRect())) continue;
            for (int i = 0; i < passes; ++i) {
                renderer.drawLight(views.view.worldToScreen(centre + copy), light->radius * views.view.zoom, c);
            }
            drawn = true;
        }
        if (drawn) ++stats.lights;
    }
    renderer.endLights();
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
    const auto drawOp = [&](const DrawOp& op, const Camera2D& camera, IRenderer2D& target) {
        const DrawItem& item = *op.item;
        if (item.tilemap != nullptr) {
            if (op.row < 0) {
                drawTilemap(*item.tilemap, item.world, camera, target, textures, stats);
            } else {
                drawTilemap(*item.tilemap, item.world, camera, target, textures, stats, op.row, op.row);
            }
        } else if (item.sprite != nullptr) {
            drawSprite(*item.sprite, item.world, camera, target, textures, stats, options.time);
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
    // Each layer through its own view of the camera, once per copy when it repeats, in its tint.
    const auto drawGroups = [&](const std::vector<LayerGroup>& list, const Camera2D& camera) {
        for (const LayerGroup& group : list) {
            const LayerCameras views = layerCameras(group.look, camera, options);
            const bool tinted = group.look != nullptr && group.look->layer.tint != colors::white;
            TintedRenderer tint(renderer, tinted ? group.look->layer.tint : colors::white);
            IRenderer2D& target = tinted ? static_cast<IRenderer2D&>(tint) : renderer;
            for (const Vec2 copy : views.copies) {
                Camera2D view = views.view;
                view.center = views.view.center - copy;
                for (const DrawOp& op : group.ops)
                    drawOp(op, view, target);
            }
        }
    };

    // Each camera draws the world in its area, by its order (docs/cameras.md).
    for (const Camera2D& camera : cameras) {
        const bool whole = camera.offset == Vec2{} && camera.viewport == screenSize;
        if (!whole) renderer.setClip(camera.area());
        if (camera.background.a > 0) renderer.fillRect(camera.area(), camera.background);
        drawGroups(groups, camera);
        if (options.lighting) drawLighting(scene, camera, renderer, options, stats);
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

// A 1-pixel outline of a world rectangle through a turned camera: its four
// sides as thin turned strips of a white square.
void turnedOutline(IRenderer2D& renderer, const Camera2D& camera, const Rect& world, Color color, TextureHandle white) {
    const Vec2 corners[4] = {
        camera.worldToScreen({world.left(), world.top()}), camera.worldToScreen({world.right(), world.top()}),
        camera.worldToScreen({world.right(), world.bottom()}), camera.worldToScreen({world.left(), world.bottom()})};
    for (int i = 0; i < 4; ++i) {
        const Vec2 a = corners[i];
        const Vec2 b = corners[(i + 1) % 4];
        SpriteDraw side;
        side.texture = white;
        side.tint = color;
        const float along = length(b - a);
        // Sides 0 and 2 run along the rectangle's width, 1 and 3 along its height.
        side.dest = Rect::fromCenter((a + b) * 0.5f, i % 2 == 0 ? Vec2{along, 1.0f} : Vec2{1.0f, along});
        side.rotation = -camera.rotation;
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
    const TextureHandle white = camera.turned() ? textures->white() : kNoTexture;
    const auto outlineOf = [&](const Rect& world, Color color) {
        if (camera.turned()) {
            turnedOutline(renderer, camera, world, color, white);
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
        if (const auto* c = scene.tryGet<BoxCollider>(e)) {
            const Rect world = c->worldRect(position);
            if (world.intersects(view)) outlineOf(world, c->isTrigger ? triggerColor : solidColor);
        }
    }
}

} // namespace px::render
