#pragma once

#include "px/project/Tileset.hpp"
#include "px/render/AvatarTextures.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/Particles.hpp"
#include "px/render/Renderer2D.hpp"
#include "px/render/Shadows.hpp"
#include "px/render/Text.hpp"
#include "px/render/TextureCache.hpp"
#include "px/scene/Scene.hpp"
#include "px/scene/Services.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace px::render {

struct SceneRenderStats {
    int sprites = 0;       // sprites submitted
    int tiles = 0;         // tiles submitted
    int culledSprites = 0; // sprites skipped because they were off-screen
    int texts = 0;         // Text components drawn
    int avatars = 0;       // Avatar components drawn
    int particles = 0;     // particle emitters drawn
    int lights = 0;        // lights drawn (0 when the scene is not dark)
    bool lit = false;      // a Lighting component darkened the scene
    int shaded = 0;        // sprites drawn through a shader (docs/shaders.md)
    int effects = 0;       // screen effects worked out (docs/screen-effects.md)
    int normalLights = 0;  // lights shaded by normal maps (docs/lighting.md#normal-maps)
    int lightDetail = 0;   // light pixels a game pixel (0 when not dark)
};

struct SceneRenderOptions {
    FontCache* fonts = nullptr; // nullptr: Text components are not drawn
    AvatarTextures* avatars = nullptr; // nullptr: Avatar components are not drawn
    bool screenTexts = true;    // the HUD (Text with `screen`); off for an editor's world view
    // The player the scene is shown to: screen texts inside another player's
    // character are not drawn (0: draw every screen text).
    int viewer = 0;
    // Where the game's screen is (an editor shows the HUD inside the game
    // camera's frame): its top-left and screen pixels per game pixel. A zero
    // size means the whole viewport at scale 1.
    Rect screenArea{};
    float screenScale = 1.0f;
    // Particles (ParticleEmitter): nullptr draws none. Update it once a frame before drawing.
    const ParticleSystem* particles = nullptr;
    // Lighting (Lighting and Light components): off for editors that want to see everything.
    bool lighting = true;
    // The game's tilesets: which tiles are solid or slopes for tilemaps that
    // cast shadows (docs/lighting.md#shadow-casters). nullptr: every tile is solid.
    const project::TilesetLibrary* tilesets = nullptr;
    // Seconds, for flickering lights, drifting layers (Layer::scroll),
    // shaders that use `time` (docs/shaders.md) and waving and shaking
    // letters (docs/text.md#text-effects).
    double time = 0.0;
    // The game's time (seconds since it started; online, the time the
    // picture shows): texts typing out show the letters typed by then
    // (docs/text.md#typing-out). Not set: every text shown whole (Studio's
    // editing view).
    std::optional<double> gameTime;
    // Studio's preview of typing out: seconds since it began; every text
    // that types out shows the letters typed by then (overrides gameTime).
    std::optional<double> typingPreview;
    // Layers' own views (docs/layers.md): parallax, zoom rate and repeated
    // copies, and with `layerDrift` drifting. Off, every layer is drawn where
    // it is placed (Studio's editing view, unless its Parallax preview is on).
    bool layerViews = true;
    bool layerDrift = true;
    // Layer numbers not drawn (Studio's Layers panel hides layers this way).
    std::vector<int> hiddenLayers;
    // The mouse or finger over the game's screen (screen pixels), for buttons' hover and
    // pressed looks; `pointerDown` while it is pressed.
    std::optional<Vec2> pointer;
    bool pointerDown = false;
    // Screen items drawn (and buttons pressed) as well as the world: the
    // player's own screen (Player Screen), or the loading screen (Loads First)
    // while the game loads (docs/client-scripts.md).
    scene::ScreenItems screenItems = scene::ScreenItems::PlayerScreen;
    // Screen effects (the Screen Effects service, docs/screen-effects.md): off
    // in Studio's editing view unless its Effects preview is on, and when the
    // player turned them off. `effectScale` is drawing units per game pixel
    // (the effects' sizes are in game pixels): Studio's editing view, its zoom.
    bool effects = true;
    float effectScale = 1.0f;
    // Screen pixels a game pixel (0: not known): the light map's detail
    // (docs/lighting.md#detail) is never more than this, rounded up.
    float screenPixels = 0.0f;
};

// The scene's screen effects that are on, in order: those on the world, or
// (`coverScreen`) those that cover the screen items too, worked out after
// them. Look-up pictures and shaders come from `textures`; a shader with a
// problem is left out (it was logged).
[[nodiscard]] EffectChain effectChain(const scene::Scene& scene, TextureCache& textures, bool coverScreen,
                                      double time = 0.0, float gamePixel = 1.0f);

// The view of a Camera component on a screen of `screen` game pixels: in its
// area (whole game pixels), at its position plus `shake` times its shake
// (0: the player turned shaking off), its zoom times `viewZoom` (zoom per
// screen size, docs/cameras.md#phones), turned. Camera::position is runtime
// state kept by runtime::updateCameras.
[[nodiscard]] Camera2D cameraFrom(const scene::Camera& camera, Vec2 screen, float viewZoom = 1.0f, float shake = 1.0f);
// The main camera: the first enabled Camera in the world (a default one
// centred at the origin, the whole screen, when there is none).
[[nodiscard]] Camera2D cameraForScene(const scene::Scene& scene, Vec2 viewport, float viewZoom = 1.0f,
                                      float shake = 1.0f);
// Every enabled camera in drawing order (by `order`, then the scene's order);
// the default one when there is none.
[[nodiscard]] std::vector<Camera2D> camerasForScene(const scene::Scene& scene, Vec2 screen, float viewZoom = 1.0f,
                                                    float shake = 1.0f);

// Draws tilemaps, sprites, avatars, particles and world texts ordered by layer
// (stable within a layer: tilemaps, then the rest in hierarchy order; by
// height on a layer sorted by height), each layer through its own view of the
// camera (Layer items in the Layers service: parallax, zoom rate, drifting,
// repeating, tint, hidden; docs/layers.md), culling anything outside the
// view; then the darkness and lights of a Lighting component; then panels and
// bars in the world (never darkened); then the screen (texts, panels, bars,
// buttons) by layer. Screen effects are worked out on the world (and, for
// those that cover it, on the screen too) when the renderer can.
SceneRenderStats renderScene(const scene::Scene& scene, const Camera2D& camera, IRenderer2D& renderer,
                             TextureCache& textures, const SceneRenderOptions& options = {});
// The same through several cameras (camerasForScene): each draws the world,
// its darkness and the world's panels in its area (filled with its
// background first); then the screen of `screenSize` game pixels, once.
SceneRenderStats renderScene(const scene::Scene& scene, std::span<const Camera2D> cameras, Vec2 screenSize,
                             IRenderer2D& renderer, TextureCache& textures, const SceneRenderOptions& options = {});
// Where a Text is drawn: the top-left of its box on the screen and screen
// pixels per font pixel. World texts sit at the entity with their anchor
// point; screen texts are measured from that point of the screen by the
// entity's own Transform position.
struct TextPlacement {
    Vec2 topLeft{};
    float pixelScale = 1.0f;
};
[[nodiscard]] TextPlacement placeText(const scene::Scene& scene, scene::Entity entity, const scene::Text& text,
                                      const TextLayout& layout, const Camera2D& camera,
                                      const SceneRenderOptions& options = {});

// Where a Panel, Bar or Button is on the screen (screen pixels), placed like a Text.
[[nodiscard]] Rect placeBox(const scene::Scene& scene, scene::Entity entity, Vec2 size, std::string_view anchor,
                            bool screen, Vec2 offset, const Camera2D& camera, const SceneRenderOptions& options = {});

// The input action of the button at `point` (screen pixels) that `options.viewer` can
// see and use, the top one when several overlap; empty when there is none.
[[nodiscard]] std::string buttonActionAt(const scene::Scene& scene, const Camera2D& camera, Vec2 point,
                                         const SceneRenderOptions& options = {});

// Darkens the scene with its Lighting component and adds its Lights (renderScene does
// this after the world, before the screen). Without `textures`, lights are
// drawn plainly: round, soft and without shadows.
void drawLighting(const scene::Scene& scene, const Camera2D& camera, IRenderer2D& renderer,
                  const SceneRenderOptions& options, SceneRenderStats& stats, TextureCache* textures = nullptr);

// The outlines (world units, clockwise on the screen) a ShadowCaster stops
// light with: its box, circle, picture or solid tiles (docs/lighting.md).
[[nodiscard]] std::vector<Outline> shadowOutlines(const scene::Scene& scene, scene::Entity entity,
                                                  TextureCache* textures = nullptr,
                                                  const project::TilesetLibrary* tilesets = nullptr);

// Debug overlay: outlines of colliders (solid = green, trigger = yellow) and
// solid tilemap cells (blue) in the camera view.
// A turned camera draws them turned with `textures`' white square (none: not drawn).
void renderCollisionOverlay(const scene::Scene& scene, const Camera2D& camera, IRenderer2D& renderer,
                            TextureCache* textures = nullptr);

} // namespace px::render
