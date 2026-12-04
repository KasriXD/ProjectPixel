#pragma once

#include "px/render/AvatarTextures.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/Particles.hpp"
#include "px/render/Renderer2D.hpp"
#include "px/render/Text.hpp"
#include "px/render/TextureCache.hpp"
#include "px/scene/Scene.hpp"
#include "px/scene/Services.hpp"

#include <optional>
#include <string>
#include <string_view>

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
    // Seconds, for flickering lights.
    double time = 0.0;
    // The mouse or finger over the game's screen (screen pixels), for buttons' hover and
    // pressed looks; `pointerDown` while it is pressed.
    std::optional<Vec2> pointer;
    bool pointerDown = false;
    // Screen items drawn (and buttons pressed) as well as the world: the
    // player's own screen (Player Screen), or the loading screen (Loads First)
    // while the game loads (docs/client-scripts.md).
    scene::ScreenItems screenItems = scene::ScreenItems::PlayerScreen;
};

// Builds a camera from the scene's first Camera component (or a default
// centred at the origin) for the given viewport size. Camera::position is
// runtime state maintained by runtime::GameSession; for a scene that is not
// being simulated (e.g. a future editor view) supply your own Camera2D.
[[nodiscard]] Camera2D cameraForScene(const scene::Scene& scene, Vec2 viewport);

// Draws tilemaps, sprites, avatars, particles and world texts ordered by layer
// (stable within a layer: tilemaps, then the rest in hierarchy order), culling
// anything outside the camera view; then the darkness and lights of a
// Lighting component; then panels and bars in the world (never darkened);
// then the screen (texts, panels, bars, buttons) by layer.
SceneRenderStats renderScene(const scene::Scene& scene, const Camera2D& camera, IRenderer2D& renderer,
                             TextureCache& textures, const SceneRenderOptions& options = {});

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
// this after the world, before the screen).
void drawLighting(const scene::Scene& scene, const Camera2D& camera, IRenderer2D& renderer,
                  const SceneRenderOptions& options, SceneRenderStats& stats);

// Debug overlay: outlines of colliders (solid = green, trigger = yellow) and
// solid tilemap cells (blue) in the camera view.
void renderCollisionOverlay(const scene::Scene& scene, const Camera2D& camera, IRenderer2D& renderer);

} // namespace px::render
