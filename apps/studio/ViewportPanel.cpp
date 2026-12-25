#include "Panels.hpp"
#include "StudioApp.hpp"

#include "px/editor/Library.hpp"
#include "px/editor/Picking.hpp"
#include "px/render/DeviceScreens.hpp"
#include "px/render/ScaledRenderer.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/runtime/TouchControls.hpp"
#include "px/scene/Colliders.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace px::studio {

using namespace px::scene;

namespace {

// Zoom levels in framebuffer pixels per world unit. Whole numbers keep
// pixel art crisp; fractions are for overviews.
constexpr float kZoomLevels[] = {0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f, 16.0f, 24.0f, 32.0f};

float nextZoom(float zoom, int direction) {
    if (direction > 0) {
        for (const float z : kZoomLevels) {
            if (z > zoom + 1e-4f) return z;
        }
        return kZoomLevels[std::size(kZoomLevels) - 1];
    }
    for (auto it = std::rbegin(kZoomLevels); it != std::rend(kZoomLevels); ++it) {
        if (*it < zoom - 1e-4f) return *it;
    }
    return kZoomLevels[0];
}

ImU32 color(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }

Entity selectedTilemap(StudioApp& app) {
    const Entity e = app.primarySelection();
    Scene* scene = app.activeScene();
    return scene != nullptr && scene->tryGet<Tilemap>(e) != nullptr ? e : kNullEntity;
}

// Cells on the line between two tile cells (inclusive), so fast strokes leave no gaps.
template <class Fn>
void forEachCellOnLine(int x0, int y0, int x1, int y1, Fn&& fn) {
    const int dx = std::abs(x1 - x0);
    const int dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1;
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 100000; ++guard) {
        fn(x0, y0);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

// The scale a device's screen is shown at in a panel this size: as large as
// fits with room for its frame and two lines of text.
float deviceShownScale(ImVec2 size, Vec2 pixels) {
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float bezel = std::max(8.0f, std::min(size.x, size.y) * 0.03f);
    return std::max(0.01f, std::min((size.x - bezel * 2.0f - 16.0f) / pixels.x,
                                    (size.y - bezel * 2.0f - line * 2.0f - 16.0f) / pixels.y));
}

void hudText(render::IRenderer2D& r, Vec2 p, const std::string& text, Color c) {
    r.drawDebugText({p.x + 1, p.y + 1}, text, Color{30, 24, 40, 200});
    r.drawDebugText(p, text, c);
}

} // namespace

Vec2 ViewportPanel::screenToWorld(ImVec2 screen, ImVec2 origin) const {
    return m_camera.screenToWorld({(screen.x - origin.x) * m_dpi, (screen.y - origin.y) * m_dpi});
}

ImVec2 ViewportPanel::worldToScreen(Vec2 world, ImVec2 origin) const {
    const Vec2 p = m_camera.worldToScreen(world);
    return {origin.x + p.x / m_dpi, origin.y + p.y / m_dpi};
}

editor::LayerViews ViewportPanel::layerViews(StudioApp& app, const Scene& scene) const {
    std::vector<int> skipped = app.hiddenLayers;
    skipped.insert(skipped.end(), app.lockedLayers.begin(), app.lockedLayers.end());
    return editor::LayerViews::of(scene, app.settings().showParallax, m_camera.center, m_camera.zoom,
                                  std::move(skipped));
}

void ViewportPanel::ensureTarget(StudioApp& app, Vec2i size, render::TextureHandle& target, Vec2i& current) {
    size.x = std::clamp(size.x, 1, 8192);
    size.y = std::clamp(size.y, 1, 8192);
    if (target != render::kNoTexture && current == size) return;
    if (target != render::kNoTexture) app.renderer().destroyTexture(target);
    target = app.renderer().createRenderTarget(size);
    current = size;
}

void ViewportPanel::frameSelection(StudioApp& app) {
    Scene* scene = app.activeScene();
    if (scene == nullptr) return;
    Rect bounds;
    bool any = false;
    std::vector<Entity> targets = app.selection();
    if (targets.empty()) targets = scene->entities();
    const scene::WorldFilter world(*scene);
    for (const Entity e : targets) {
        if (!world.inWorld(e)) continue; // not in the level: nothing to show
        const Rect b = editor::entityBounds(*scene, e);
        if (b.empty()) continue;
        bounds = any ? unite(bounds, b) : b;
        any = true;
    }
    if (!any) return;
    m_camera.center = bounds.center();
    // Fit the bounds with some margin, using a whole-number zoom where possible.
    const float fit = std::min(m_camera.viewport.x / std::max(bounds.w * 1.3f, 32.0f),
                               m_camera.viewport.y / std::max(bounds.h * 1.3f, 32.0f));
    float zoom = kZoomLevels[0];
    for (const float z : kZoomLevels) {
        if (z <= fit) zoom = z;
    }
    m_camera.zoom = zoom;
}

void ViewportPanel::draw(StudioApp& app) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    const bool visible =
        ImGui::Begin(kSceneWindow, nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!visible) {
        app.setGameInputFocus(false);
        ImGui::End();
        return;
    }
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (focused && !app.playing()) app.entityShortcuts = true;
    app.setGameInputFocus(focused && app.playing());
    Scene* scene = app.activeScene();
    if (scene == nullptr) {
        ImGui::TextDisabled("No scene is open.");
        ImGui::End();
        return;
    }
    drawToolbar(app);
    const ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 8.0f || size.y < 8.0f) {
        ImGui::End();
        return;
    }
    m_dpi = std::max(0.5f, ImGui::GetIO().DisplayFramebufferScale.x);
    if (app.playing() && app.gameCameraInPlay) {
        drawGameView(app, size);
    } else {
        drawSceneView(app, size);
    }
    ImGui::End();
}

void ViewportPanel::drawToolbar(StudioApp& app) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6.0f, 3.0f});
    ImGui::SetCursorPos({ImGui::GetCursorPosX() + 6.0f, ImGui::GetCursorPosY() + 4.0f});
    const auto toolButton = [&](const char* label, Tool t, const char* tip) {
        const bool active = app.tool == t;
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive));
        if (ImGui::Button(label)) app.tool = t;
        if (active) ImGui::PopStyleColor();
        ui::tooltip(tip);
        ImGui::SameLine();
    };
    const bool playing = app.playing();
    if (!(playing && app.gameCameraInPlay)) {
        toolButton("Select", Tool::Select, "Select and move entities (1). Drag empty space to select an area. Right-click one for more.");
        toolButton("Paint", Tool::Paint, "Paint tiles into the selected tilemap (3)");
        toolButton("Erase", Tool::Erase, "Erase tiles of the selected tilemap (4)");
        toolButton("Rect", Tool::Rectangle, "Fill a rectangle of tiles: drag over it (5). Right-drag erases.");
        toolButton("Fill", Tool::Fill, "Bucket fill: click to replace a tile and the same tiles touching it (6). "
                                       "Right-click erases them.");
        toolButton("Pan", Tool::Pan, "Drag to move the view (2). WASD, the right or middle mouse button also move it.");
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        auto& s = app.settings();
        ImGui::Checkbox("Grid", &s.showGrid);
        ImGui::SameLine();
        ImGui::Checkbox("Snap", &s.snapToGrid);
        ui::tooltip("Snap moved entities to the grid (hold Alt while dragging to move freely)");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 3.5f);
        ImGui::DragFloat("##grid", &s.gridSize, 0.25f, 1.0f, 256.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
        ui::tooltip("Grid size in world units");
        ImGui::SameLine();
        ImGui::Checkbox("Colliders", &s.showColliders);
        ImGui::SameLine();
        ImGui::Checkbox("Lights", &s.showLighting);
        ui::tooltip("Show the darkness and lights of a Lighting component while editing (games always show them)");
        ImGui::SameLine();
        ImGui::Checkbox("Parallax", &s.showParallax);
        ui::tooltip("Show each layer moved by its parallax as the view moves, as the game does; layers are "
                    "listed in View > Layers (docs/layers.md)");
        ImGui::SameLine();
        ImGui::Checkbox("Effects", &s.showEffects);
        ui::tooltip("Show the screen effects (glow, colours, blur, distortion, old screen) while editing, as the "
                    "game does; they are in the Screen Effects service (docs/screen-effects.md)");
        ImGui::SameLine();
        ImGui::TextDisabled("%.0f%%", m_camera.zoom / m_dpi * 100.0f);
        ui::tooltip("Zoom (mouse wheel). F frames the selection.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Frame")) frameSelection(app);
    }
    if (playing) {
        ImGui::SameLine();
        ImGui::Checkbox("Game camera", &app.gameCameraInPlay);
        ui::tooltip("Show what the player sees, or a free editor camera to inspect the running game");
        if (app.gameCameraInPlay) {
            ImGui::SameLine();
            drawDeviceChoice(app);
        }
        ImGui::SameLine();
        ImGui::TextColored(ui::kPlayColor, "%s", app.play()->paused() ? "PAUSED" : "PLAYING");
    }
    ImGui::PopStyleVar();
    ImGui::Separator();
}

void ViewportPanel::drawSceneView(StudioApp& app, ImVec2 size) {
    Scene& scene = *app.activeScene();
    const Vec2i pixels{static_cast<int>(size.x * m_dpi), static_cast<int>(size.y * m_dpi)};
    ensureTarget(app, pixels, m_sceneTarget, m_sceneTargetSize);
    m_camera.viewport = {static_cast<float>(m_sceneTargetSize.x), static_cast<float>(m_sceneTargetSize.y)};
    m_camera.pixelSnap = true;
    // The first frames run before the docking layout settles the window
    // size, so the initial framing is repeated for a few frames.
    if (!m_cameraReady || m_initFrames > 0) {
        if (!m_cameraReady) m_initFrames = 3;
        m_cameraReady = true;
        --m_initFrames;
        m_camera.zoom = 2.0f * m_dpi;
        const auto* project = app.project();
        if (project != nullptr) {
            const Vec2i res = project->manifest().settings.display.virtualResolution;
            float zoom = kZoomLevels[0];
            for (const float z : kZoomLevels) {
                if (static_cast<float>(res.x) * z <= m_camera.viewport.x && static_cast<float>(res.y) * z <= m_camera.viewport.y) {
                    zoom = z;
                }
            }
            m_camera.zoom = std::max(zoom, 1.0f);
            m_camera.center = {static_cast<float>(res.x) * 0.5f, static_cast<float>(res.y) * 0.5f};
        }
        const scene::WorldFilter world(scene);
        for (const Entity e : scene.entities()) {
            if (scene.tryGet<Camera>(e) != nullptr && scene.tryGet<Transform>(e) != nullptr && world.inWorld(e)) {
                m_camera.center = scene.worldPosition(e);
                break;
            }
        }
    }

    auto& renderer = app.renderer();
    if (m_sceneTarget != render::kNoTexture && app.textures() != nullptr) {
        // Playing with smooth movement: between ticks, for this picture only.
        std::optional<runtime::TickBlend::Scope> blended;
        app.blendPlay(blended, scene);
        renderer.setRenderTarget(m_sceneTarget);
        renderer.beginFrame(scene.settings().backgroundColor);
        // The HUD (screen texts) is shown inside the frame of the game camera.
        render::SceneRenderOptions drawing;
        drawing.fonts = app.fonts();
        drawing.avatars = app.avatars();
        m_effectsTime += ImGui::GetIO().DeltaTime;
        m_sceneParticles.update(scene, ImGui::GetIO().DeltaTime);
        drawing.particles = &m_sceneParticles;
        drawing.time = m_effectsTime;
        // Texts typing out (docs/text.md#typing-out): while playing, as the game
        // types them; while editing, whole, or from the Inspector's Preview Typing.
        if (app.playing()) {
            drawing.gameTime = app.play()->session().elapsedSeconds();
        } else if (app.typingPreviewStart) {
            drawing.typingPreview = ImGui::GetTime() - *app.typingPreviewStart;
        }
        drawing.tilesets = app.tilesets();
        drawing.lighting = app.playing() || app.settings().showLighting;
        // Layers (docs/layers.md#in-studio): their own views only with the Parallax preview, drifting only
        // while the game runs, and the layers hidden in View > Layers left out.
        drawing.layerViews = app.settings().showParallax;
        drawing.layerDrift = app.playing();
        drawing.hiddenLayers = app.hiddenLayers;
        // Screen effects (docs/screen-effects.md#in-studio): with the Effects preview or while
        // the game runs; their game pixels are the view's zoom.
        drawing.effects = app.playing() || app.settings().showEffects;
        drawing.effectScale = m_camera.zoom;
        if (const auto* project = app.project()) {
            const Vec2i res = project->manifest().settings.display.virtualResolution;
            render::Camera2D game = render::cameraForScene(scene, {static_cast<float>(res.x), static_cast<float>(res.y)});
            if (!app.playing()) {
                // Not running: where the camera starts, as the "camera view" frame shows it
                // (on what it follows, else where its entity is placed).
                const scene::WorldFilter world(scene);
                for (const Entity e : scene.entities()) {
                    const auto* cam = scene.tryGet<Camera>(e);
                    if (cam == nullptr || !cam->enabled || scene.tryGet<Transform>(e) == nullptr || !world.inWorld(e)) {
                        continue;
                    }
                    game.center = scene.worldPosition(e);
                    if (const Entity followed = scene.findById(cam->follow);
                        !followed.isNull() && scene.tryGet<Transform>(followed) != nullptr) {
                        game.center = scene.worldPosition(followed);
                    }
                    game.center = game.center + cam->offset;
                    game.zoom = cam->zoom;
                    break;
                }
            }
            game.zoom = game.zoom > 0.0f ? game.zoom : 1.0f;
            const Vec2 half{static_cast<float>(res.x) * 0.5f / game.zoom, static_cast<float>(res.y) * 0.5f / game.zoom};
            const Vec2 topLeft = m_camera.worldToScreen(game.center - half);
            drawing.screenScale = m_camera.zoom / game.zoom;
            drawing.screenArea = {topLeft.x, topLeft.y, static_cast<float>(res.x) * drawing.screenScale,
                                  static_cast<float>(res.y) * drawing.screenScale};
        }
        m_sceneStats = render::renderScene(scene, m_camera, renderer, *app.textures(), drawing);
        renderer.setRenderTarget(render::kNoTexture);
    }
    const ImVec2 origin = ui::snapToPixel(ImGui::GetCursorScreenPos());
    ImGui::InvisibleButton("canvas", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::addPixelImage(dl, ui::textureId(app, m_sceneTarget), origin,
                      {origin.x + static_cast<float>(m_sceneTargetSize.x) / m_dpi,
                       origin.y + static_cast<float>(m_sceneTargetSize.y) / m_dpi});
    m_hovered = ImGui::IsItemHovered();
    handleDrop(app, origin);
    handleInput(app, scene, origin, size);
    drawContextMenu(app);
    dl->PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);
    drawOverlays(app, scene, origin, size);
    dl->PopClipRect();
}

bool ViewportPanel::previewDevice(std::string_view id) {
    if (id.empty()) {
        m_device = 0;
        return true;
    }
    const auto devices = render::deviceScreens();
    for (std::size_t i = 0; i < devices.size(); ++i) {
        if (devices[i].id == id) {
            m_device = static_cast<int>(i) + 1;
            return true;
        }
    }
    return false;
}

void ViewportPanel::drawDeviceChoice(StudioApp& app) {
    const auto devices = render::deviceScreens();
    const char* current = m_device > 0 ? devices[static_cast<std::size_t>(m_device - 1)].name.data() : "Game window";
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::BeginCombo("##screen", current)) {
        if (ImGui::Selectable("Game window", m_device == 0)) m_device = 0;
        for (std::size_t i = 0; i < devices.size(); ++i) {
            const bool chosen = m_device == static_cast<int>(i) + 1;
            if (ImGui::Selectable(devices[i].name.data(), chosen)) m_device = static_cast<int>(i) + 1;
        }
        ImGui::EndCombo();
    }
    ui::tooltip("Preview the game on a phone, tablet or computer screen: its shape, notch and safe area, the "
                "player's text and menus at their real size, touch controls, and your screen items' phone or "
                "tablet size (Project Settings)");
    const auto* project = app.project();
    if (m_device > 0 && project != nullptr &&
        devices[static_cast<std::size_t>(m_device - 1)].kind != render::ScreenKind::Computer &&
        project->manifest().settings.display.heldAs() == project::Orientation::Any) {
        ImGui::SameLine();
        if (ImGui::SmallButton(m_upright ? "Turn sideways" : "Turn upright")) m_upright = !m_upright;
        ui::tooltip("This game can be held either way (Project Settings > Phones held)");
    }
}

void ViewportPanel::drawGameView(StudioApp& app, ImVec2 size) {
    auto* play = app.play();
    const auto* project = app.project();
    if (play == nullptr || project == nullptr) return;
    Scene& scene = play->session().scene();
    const auto& display = project->manifest().settings.display;
    const Vec2i base = display.virtualResolution;

    // The screen previewed: the game window, or a device held the way the game is.
    const render::DeviceScreen* device =
        m_device > 0 && m_device <= static_cast<int>(render::deviceScreens().size())
            ? &render::deviceScreens()[static_cast<std::size_t>(m_device - 1)]
            : nullptr;
    Vec2i res = base;
    render::DeviceView deviceView;
    render::PresentationLayout layout;
    m_preview = {};
    if (device != nullptr) {
        const project::Orientation held = display.heldAs();
        m_preview.sideways = held == project::Orientation::Landscape || (held == project::Orientation::Any && !m_upright);
        deviceView = render::deviceView(*device, m_preview.sideways);
        render::PresentationInput in;
        in.base = base;
        in.safe = deviceView.safe;
        in.integer = display.scaling == project::ScalingMode::Integer;
        in.expand = display.fit == project::ScreenFit::Expand;
        layout = render::computePresentation(in);
        res = layout.size;
        render::UiScaleInput ui;
        ui.screen = res;
        ui.gameScale = layout.scale;
        ui.displayScale = device->displayScale;
        m_preview.uiFactor = render::computeUiScale(ui).factor;
        const float wanted = device->kind == render::ScreenKind::Phone    ? display.phoneScreenScale
                             : device->kind == render::ScreenKind::Tablet ? display.tabletScreenScale
                                                                          : 1.0f;
        m_preview.itemScale = render::screenItemScale(wanted, layout.scale, in.integer && layout.scale >= 1.0f);
        m_preview.scale = layout.scale;
        // The world closer on phones and tablets if the game asks (docs/cameras.md#phones).
        m_preview.worldZoom = device->kind == render::ScreenKind::Phone    ? display.phoneWorldZoom
                              : device->kind == render::ScreenKind::Tablet ? display.tabletWorldZoom
                                                                           : 1.0f;
    }
    m_preview.screen = res;
    const Vec2 view{static_cast<float>(res.x), static_cast<float>(res.y)};
    play->session().setViewSize(view); // the camera shows as much of the world as that screen would
    play->session().setViewZoom(m_preview.worldZoom);
    // Smooth movement (docs/smooth-movement.md): the game is drawn at about the
    // panel's own pixels (up to 4 a game pixel), so things move between game
    // pixels as they will on a screen. Pixel movement: at the game's pixels.
    float k = 1.0f;
    if (app.smoothMovement()) {
        float panel = 1.0f; // panel pixels a game pixel is shown at
        if (device == nullptr) {
            panel = std::min(size.x * m_dpi / view.x, size.y * m_dpi / view.y);
            if (panel >= 1.0f) panel = std::floor(panel);
        } else {
            const Vec2 px{static_cast<float>(deviceView.pixels.x), static_cast<float>(deviceView.pixels.y)};
            panel = layout.area.w * deviceShownScale(size, px) * m_dpi / view.x;
        }
        k = std::clamp(std::round(panel), 1.0f, 4.0f);
    }
    m_preview.drawScale = k;
    ensureTarget(app,
                 {static_cast<int>(static_cast<float>(res.x) * k), static_cast<int>(static_cast<float>(res.y) * k)},
                 m_gameTarget, m_gameTargetSize);
    // Between ticks, for this picture only.
    std::optional<runtime::TickBlend::Scope> blended;
    app.blendPlay(blended, scene);
    // Every enabled camera in its area of the screen (docs/cameras.md).
    std::vector<render::Camera2D> cameras = render::camerasForScene(scene, view, m_preview.worldZoom);
    if (app.smoothMovement()) {
        for (render::Camera2D& camera : cameras) {
            camera.snap = k;
            camera.smoothPixelArt = true;
        }
    }
    const render::Camera2D& camera = cameras.front(); // the main camera
    auto& window = app.renderer();
    render::ScaledRenderer scaled(window, k);
    render::IRenderer2D& r = k != 1.0f ? static_cast<render::IRenderer2D&>(scaled) : window;
    window.setRenderTarget(m_gameTarget);
    r.beginFrame(scene.settings().backgroundColor);
    render::SceneRenderOptions drawing;
    drawing.fonts = app.fonts();
    drawing.avatars = app.avatars();
    m_gameParticles.update(scene, ImGui::GetIO().DeltaTime);
    drawing.particles = &m_gameParticles;
    drawing.time = m_effectsTime;
    if (app.playing()) {
        drawing.gameTime = app.play()->session().elapsedSeconds();
    } else if (app.typingPreviewStart) {
        drawing.typingPreview = ImGui::GetTime() - *app.typingPreviewStart;
    }
    drawing.tilesets = app.tilesets();
    drawing.screenPixels = k; // light detail at most the panel's pixels (docs/lighting.md#detail)
    drawing.pointer = m_gamePointer;
    drawing.pointerDown = m_gamePointer.has_value() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (m_preview.itemScale != 1.0f) {
        drawing.screenArea = {0.0f, 0.0f, view.x, view.y};
        drawing.screenScale = m_preview.itemScale;
    }
    render::renderScene(scene, cameras, view, r, *app.textures(), drawing);
    if (app.settings().showColliders && !app.gameCameraInPlay) {
        render::renderCollisionOverlay(scene, camera, r, app.textures());
    }

    // A minimal HUD, like px-player's (objective, win banner, script errors),
    // at the size the player's text has on the previewed screen.
    render::ScaledRenderer hud(r, m_preview.uiFactor);
    const Vec2 hudView{view.x / m_preview.uiFactor, view.y / m_preview.uiFactor};
    const auto& state = play->session().state();
    constexpr float g = render::IRenderer2D::kDebugGlyphSize;
    if (!state.objective.empty()) hudText(hud, {6, 6}, state.objective, Color{255, 236, 140, 255});
    if (state.levelComplete) {
        std::string line = state.completionMessage.empty() ? std::string("LEVEL COMPLETE!") : state.completionMessage;
        const std::size_t maxChars = static_cast<std::size_t>(std::max(1.0f, (hudView.x - 32.0f) / g));
        if (line.size() > maxChars) line.resize(maxChars);
        const float w = g * static_cast<float>(line.size()) + 24.0f;
        const Rect box{std::round((hudView.x - w) * 0.5f), std::round(hudView.y * 0.5f - 14.0f), w, 28.0f};
        hud.fillRect(box, Color{20, 16, 40, 200});
        hud.drawRect(box, Color{255, 236, 140, 255});
        hudText(hud, {std::round((hudView.x - g * static_cast<float>(line.size())) * 0.5f), box.y + 10.0f}, line,
                Color{255, 236, 140, 255});
    }
    if (state.scriptErrors > 0) {
        const std::string line = std::format("SCRIPT ERRORS: {} (SEE CONSOLE)", state.scriptErrors);
        hud.fillRect({0, std::floor(hudView.y) - 12.0f, std::ceil(hudView.x), 12.0f}, Color{120, 20, 30, 220});
        hud.drawDebugText({4, std::floor(hudView.y) - 10.0f}, line, colors::white);
    }
    window.setRenderTarget(render::kNoTexture);
    blended.reset();

    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("game", size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(cursor, {cursor.x + size.x, cursor.y + size.y}, color(12, 12, 16));
    ImVec2 p0;
    ImVec2 shown;
    // Panel pixels per game pixel, for drawing over the game.
    float perGamePixel = 1.0f;
    if (device == nullptr) {
        // Largest whole-number scale that fits, centred (crisp pixels, like px-player).
        const float fit = std::min(size.x * m_dpi / view.x, size.y * m_dpi / view.y);
        const float scale = fit >= 1.0f ? std::floor(fit) : fit;
        shown = {view.x * scale / m_dpi, view.y * scale / m_dpi};
        p0 = {cursor.x + (size.x - shown.x) * 0.5f, cursor.y + (size.y - shown.y) * 0.5f};
    } else {
        // The device, as large as fits with room for its frame and a line of text.
        const float line = ImGui::GetTextLineHeightWithSpacing();
        const float bezel = std::max(8.0f, std::min(size.x, size.y) * 0.03f);
        const Vec2 px{static_cast<float>(deviceView.pixels.x), static_cast<float>(deviceView.pixels.y)};
        const float s = deviceShownScale(size, px);
        const ImVec2 screen0{std::round(cursor.x + (size.x - px.x * s) * 0.5f),
                             std::round(cursor.y + (size.y - line * 2.0f - px.y * s) * 0.5f)};
        const ImVec2 screen1{screen0.x + px.x * s, screen0.y + px.y * s};
        const float corner = device->cornerRadius * s;
        if (device->kind == render::ScreenKind::Computer) {
            dl->AddRectFilled({screen0.x - bezel, screen0.y - bezel}, {screen1.x + bezel, screen1.y + bezel},
                              color(40, 42, 50), 4.0f);
        } else {
            dl->AddRectFilled({screen0.x - bezel, screen0.y - bezel}, {screen1.x + bezel, screen1.y + bezel},
                              color(40, 42, 50), corner + bezel);
        }
        dl->AddRectFilled(screen0, screen1, color(0, 0, 0), corner);
        p0 = {screen0.x + layout.area.x * s, screen0.y + layout.area.y * s};
        shown = {layout.area.w * s, layout.area.h * s};
        // The image is drawn below; the notch or camera hole goes over it.
        ui::addPixelImage(dl, ui::textureId(app, m_gameTarget), p0, {p0.x + shown.x, p0.y + shown.y});
        // Rounded corners hide the game's corners when it reaches them.
        if (corner > 0.5f) {
            const ImU32 black = color(0, 0, 0);
            dl->PathClear();
            for (int c = 0; c < 4; ++c) {
                const bool right = c == 1 || c == 2;
                const bool bottom = c >= 2;
                const ImVec2 corner0{right ? screen1.x : screen0.x, bottom ? screen1.y : screen0.y};
                const ImVec2 centre{right ? corner0.x - corner : corner0.x + corner,
                                    bottom ? corner0.y - corner : corner0.y + corner};
                const float start = c == 0 ? IM_PI : c == 1 ? IM_PI * 1.5f : c == 2 ? 0.0f : IM_PI * 0.5f;
                dl->PathLineTo(corner0);
                dl->PathArcTo(centre, corner, start, start + IM_PI * 0.5f, 12);
                dl->PathFillConvex(black);
            }
        }
        if (deviceView.cutout.w > 0.0f) {
            const Rect c = deviceView.cutout;
            dl->AddRectFilled({screen0.x + c.x * s, screen0.y + c.y * s},
                              {screen0.x + (c.x + c.w) * s, screen0.y + (c.y + c.h) * s}, color(30, 30, 36), // seen on the black
                              std::min(c.w, c.h) * s * 0.5f);
        }
        // The safe area's edge, faintly, where the game keeps clear.
        const Rect sa = deviceView.safe;
        if (sa.x > 0.0f || sa.y > 0.0f || sa.w < px.x || sa.h < px.y) {
            dl->AddRect({screen0.x + sa.x * s, screen0.y + sa.y * s},
                        {screen0.x + (sa.x + sa.w) * s, screen0.y + (sa.y + sa.h) * s}, color(90, 160, 255, 70));
        }
        const std::string about =
            std::format("{}{}: the game {} x {} at {:.2f}x; text {:.0f} pixels a letter pixel{}", device->name,
                        device->kind == render::ScreenKind::Computer ? ""
                        : m_preview.sideways                         ? " held sideways"
                                                                     : " held upright",
                        res.x, res.y, layout.scale, m_preview.uiFactor * layout.scale,
                        m_preview.itemScale != 1.0f ? std::format("; screen items {:.0f}%", m_preview.itemScale * 100.0f)
                                                    : std::string());
        dl->AddText({cursor.x + 8.0f, screen1.y + bezel + 6.0f}, color(170, 175, 185), about.c_str());
    }
    if (device == nullptr) ui::addPixelImage(dl, ui::textureId(app, m_gameTarget), p0, {p0.x + shown.x, p0.y + shown.y});
    perGamePixel = view.x > 0.0f ? shown.x / view.x : 1.0f;

    // Phones and tablets: the built-in touch controls where the player puts
    // them (runtime::TouchControls, at the device's density).
    if (device != nullptr && device->kind != render::ScreenKind::Computer && project->manifest().settings.touch.show) {
        runtime::TouchLayout touchLayout;
        touchLayout.pixelsPerMm = deviceView.pixelsPerMm(*device) / std::max(layout.scale, 0.01f);
        touchLayout.game = &project->manifest().settings.touch;
        const runtime::TouchControls touch(play->session().actions(), view, touchLayout);
        const auto at = [&](Vec2 p) { return ImVec2{p0.x + p.x * perGamePixel, p0.y + p.y * perGamePixel}; };
        const ImU32 fill = color(16, 16, 28, 90);
        const ImU32 edge = color(255, 255, 255, 150);
        const auto stick = touch.stick();
        if (stick.shown) {
            dl->AddCircleFilled(at(stick.base), stick.radius * perGamePixel, fill);
            dl->AddCircle(at(stick.base), stick.radius * perGamePixel, edge, 0, 1.5f);
            dl->AddCircleFilled(at(stick.knob), stick.knobRadius * perGamePixel, color(255, 255, 255, 90));
        }
        for (const runtime::TouchButton& b : touch.buttons()) {
            const Vec2 c{b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f};
            if (b.round) {
                dl->AddCircleFilled(at(c), b.area.w * 0.5f * perGamePixel, fill);
                dl->AddCircle(at(c), b.area.w * 0.5f * perGamePixel, edge, 0, 1.5f);
            } else {
                dl->AddRectFilled(at({b.area.x, b.area.y}), at({b.area.x + b.area.w, b.area.y + b.area.h}), fill);
                dl->AddRect(at({b.area.x, b.area.y}), at({b.area.x + b.area.w, b.area.y + b.area.h}), edge);
            }
            const ImVec2 ts = ImGui::CalcTextSize(b.label.c_str());
            const ImVec2 cc = at(c);
            dl->AddText({cc.x - ts.x * 0.5f, cc.y - ts.y * 0.5f}, color(255, 255, 255, 220), b.label.c_str());
        }
        const Rect& pause = touch.pauseButton();
        const Vec2 pc{pause.x + pause.w * 0.5f, pause.y + pause.h * 0.5f};
        dl->AddCircleFilled(at(pc), pause.w * 0.5f * perGamePixel, fill);
        dl->AddCircle(at(pc), pause.w * 0.5f * perGamePixel, edge, 0, 1.5f);
    }

    if (ImGui::IsItemClicked()) ImGui::SetWindowFocus();
    // The game's own buttons, under the mouse.
    m_gamePointer.reset();
    if (ImGui::IsItemHovered() && shown.x > 0.0f && shown.y > 0.0f) {
        const ImVec2 mouse = ImGui::GetMousePos();
        const Vec2 pointAt{(mouse.x - p0.x) / shown.x * view.x, (mouse.y - p0.y) / shown.y * view.y};
        if (pointAt.x >= 0.0f && pointAt.y >= 0.0f && pointAt.x < view.x && pointAt.y < view.y) m_gamePointer = pointAt;
    }
    std::uint32_t held = 0;
    std::uint32_t clicked = 0;
    if (m_gamePointer) {
        const std::string action = render::buttonActionAt(scene, camera, *m_gamePointer, drawing);
        const int index = action.empty() ? -1 : static_cast<int>(play->session().actions().find(action));
        if (index >= 0 && index < 32) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) held |= 1u << index;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked |= 1u << index;
        }
    }
    app.setUiActions(held, clicked);
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const char* hint = focused ? "Keyboard goes to the game. F5 stops, F6 pauses."
                               : "Click the game to give it the keyboard.";
    dl->AddText({cursor.x + 8.0f, cursor.y + size.y - ImGui::GetFontSize() - 6.0f},
                focused ? color(160, 165, 175) : color(255, 200, 120), hint);
}

void ViewportPanel::handleDrop(StudioApp& app, ImVec2 origin) {
    if (app.playing() || !ImGui::BeginDragDropTarget()) return;
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kLibraryPayload)) {
        ui::LibraryPayload item;
        std::memcpy(&item, payload->Data, sizeof(item));
        const Vec2 world = screenToWorld(ImGui::GetMousePos(), origin);
        switch (item.kind) {
            case ui::LibraryPayload::Kind::Object:
                app.insertLibraryObject(static_cast<std::size_t>(item.object), world);
                break;
            case ui::LibraryPayload::Kind::Image: app.insertLibraryImage(item.asset, world); break;
            case ui::LibraryPayload::Kind::Behaviour:
                if (app.document() != nullptr) app.attachLibraryScript(item.asset, editor::pick(app.document()->scene(), world));
                break;
            case ui::LibraryPayload::Kind::Shader:
                if (app.document() != nullptr)
                    app.applyLibraryShader(item.asset, editor::pick(app.document()->scene(), world));
                break;
            case ui::LibraryPayload::Kind::Effect: app.addEffectLook(static_cast<std::size_t>(item.object)); break;
        }
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(ui::kAssetPayload)) {
        assets::AssetId id;
        std::memcpy(&id, payload->Data, sizeof(id));
        auto* project = app.project();
        auto* doc = app.document();
        const auto* entry = project != nullptr ? project->asset(id) : nullptr;
        if (entry != nullptr && doc != nullptr) {
            const Vec2 world = app.placeOnGrid(screenToWorld(ImGui::GetMousePos(), origin));
            switch (entry->type) {
                case assets::AssetType::Texture: {
                    // One undo step: create, then size the sprite like the image (in game
                    // pixels: a picture with more detail is drawn smaller).
                    doc->beginEdit("Create Sprite");
                    const Entity e = doc->createEntity(editor::EntityPreset::Sprite, entry->name, kNullEntity, world, id);
                    const Vec2i texSize = app.renderer().textureSize(app.textures()->get(id));
                    if (texSize.x > 0 && texSize.y > 0) {
                        const auto detail = static_cast<float>(project->assets().detailOf(id));
                        doc->sceneForEdit().get<Sprite>(e).size = {static_cast<float>(texSize.x) / detail,
                                                                   static_cast<float>(texSize.y) / detail};
                        doc->markChanged();
                    }
                    doc->endEdit();
                    break;
                }
                case assets::AssetType::Script: {
                    const Entity target = editor::pick(doc->scene(), screenToWorld(ImGui::GetMousePos(), origin));
                    if (target.isNull()) {
                        app.notify("Drop a script onto an entity to attach it", true);
                    } else if (auto ok = doc->attachScript(target, id); !ok) {
                        app.notify(ok.error().message, true);
                    } else {
                        doc->select(target);
                        app.notify(std::format("Attached {} to {}", entry->name,
                                               doc->scene().get<EntityInfo>(target).name));
                    }
                    break;
                }
                case assets::AssetType::Scene: app.requestOpenScene(id); break;
                case assets::AssetType::Prefab: app.placePrefab(id, world); break;
                case assets::AssetType::Sound:
                    (void)doc->createEntity(editor::EntityPreset::SoundSource, entry->name, kNullEntity, world, id);
                    break;
                case assets::AssetType::Font: {
                    // Onto a text: its font; elsewhere: a new text in that font.
                    const Entity target = editor::pick(doc->scene(), screenToWorld(ImGui::GetMousePos(), origin));
                    if (!target.isNull() && doc->scene().tryGet<Text>(target) != nullptr) {
                        doc->beginEdit("Set Font");
                        doc->sceneForEdit().get<Text>(target).font = id;
                        doc->markChanged();
                        doc->endEdit();
                    } else {
                        (void)doc->createEntity(editor::EntityPreset::Text, {}, kNullEntity, world, id);
                    }
                    break;
                }
                case assets::AssetType::Tileset: app.openTileset(id); break;
                case assets::AssetType::Graph: {
                    const Entity target = editor::pick(doc->scene(), screenToWorld(ImGui::GetMousePos(), origin));
                    if (target.isNull()) {
                        app.notify("Drop a visual script onto an entity to attach it", true);
                    } else if (auto ok = doc->attachScript(target, id); !ok) {
                        app.notify(ok.error().message, true);
                    } else {
                        doc->select(target);
                    }
                    break;
                }
                case assets::AssetType::Animation: {
                    const Entity target = editor::pick(doc->scene(), screenToWorld(ImGui::GetMousePos(), origin));
                    if (target.isNull()) {
                        app.notify("Drop an animation onto an entity with a sprite", true);
                    } else {
                        app.useAnimation(id, target);
                    }
                    break;
                }
                case assets::AssetType::Shader: {
                    // Onto a sprite: its material (docs/shaders.md).
                    const Entity target = editor::pick(doc->scene(), screenToWorld(ImGui::GetMousePos(), origin));
                    if (target.isNull() || doc->scene().tryGet<Sprite>(target) == nullptr) {
                        app.notify("Drop a shader onto a sprite to change how it looks", true);
                    } else if (auto set = editor::setSpriteShader(*doc, target, id); !set) {
                        app.notify(set.error().message, true);
                    } else {
                        doc->select(target);
                    }
                    break;
                }
            }
        }
    }
    ImGui::EndDragDropTarget();
}

void ViewportPanel::openContextMenu(StudioApp& app, Scene& scene, Vec2 world) {
    const float handle = 8.0f * m_dpi / m_camera.zoom;
    const editor::LayerViews views = layerViews(app, scene);
    const Entity target = editor::pick(scene, world, handle, &views);
    m_menuWorld = world;
    m_menuEntity = target.isNull() ? Guid{} : scene.get<EntityInfo>(target).id;
    // Like the Explorer: right-clicking something outside the selection selects it.
    if (!target.isNull() && !app.document()->isSelected(target)) app.select(target);
    ImGui::OpenPopup("sceneMenu");
}

void ViewportPanel::drawContextMenu(StudioApp& app) {
    if (!ImGui::BeginPopup("sceneMenu")) return;
    editor::SceneDocument* doc = app.document();
    if (doc == nullptr || app.playing()) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const Entity entity = m_menuEntity.isNil() ? kNullEntity : doc->scene().findById(m_menuEntity);
    if (!entity.isNull()) {
        app.drawEntityMenu(entity); // the same menu as in the Explorer
    } else {
        // Empty space: make something here.
        if (ImGui::BeginMenu("Create Here")) {
            for (const auto preset : {editor::EntityPreset::Sprite, editor::EntityPreset::Tilemap,
                                      editor::EntityPreset::SolidBlock, editor::EntityPreset::Trigger,
                                      editor::EntityPreset::Camera, editor::EntityPreset::Text,
                                      editor::EntityPreset::SoundSource, editor::EntityPreset::Empty}) {
                if (ImGui::MenuItem(std::string(editor::presetName(preset)).c_str())) {
                    const Entity created = app.createEntity(preset);
                    if (!created.isNull() && doc->scene().tryGet<Transform>(created) != nullptr) {
                        doc->beginEdit("Place");
                        doc->sceneForEdit().setWorldPosition(created, app.placeOnGrid(m_menuWorld));
                        doc->markChanged();
                        doc->endEdit();
                    }
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, ImGui::GetClipboardText() != nullptr)) {
            if (const char* text = ImGui::GetClipboardText()) {
                auto pasted = doc->paste(text, &app.project()->assets());
                if (!pasted) app.notify(pasted.error().message, true);
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Select All", "Ctrl+A")) doc->setSelection(doc->scene().children(kNullEntity));
        if (ImGui::MenuItem("Frame Everything", "F")) {
            doc->clearSelection();
            frameSelection(app);
        }
    }
    ImGui::EndPopup();
}

void ViewportPanel::handleInput(StudioApp& app, Scene& scene, ImVec2 origin, ImVec2 size) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;
    const Vec2 world = screenToWorld(mouse, origin);
    auto* doc = app.document();
    const bool playing = app.playing();

    // Zoom around the mouse.
    if (m_hovered && io.MouseWheel != 0.0f) {
        const Vec2 before = world;
        m_camera.zoom = nextZoom(m_camera.zoom, io.MouseWheel > 0.0f ? 1 : -1);
        const Vec2 after = screenToWorld(mouse, origin);
        m_camera.center += before - after;
    }

    // Keyboard (when the scene view has focus and nobody is typing).
    const bool keyboard = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput;
    if (keyboard && !playing) {
        // Tools on the number keys (WASD moves the view).
        if (!io.KeyCtrl && !io.KeyAlt) {
            if (ImGui::IsKeyPressed(ImGuiKey_1, false)) app.tool = Tool::Select;
            if (ImGui::IsKeyPressed(ImGuiKey_2, false)) app.tool = Tool::Pan;
            if (ImGui::IsKeyPressed(ImGuiKey_3, false)) app.tool = Tool::Paint;
            if (ImGui::IsKeyPressed(ImGuiKey_4, false)) app.tool = Tool::Erase;
            if (ImGui::IsKeyPressed(ImGuiKey_5, false)) app.tool = Tool::Rectangle;
            if (ImGui::IsKeyPressed(ImGuiKey_6, false)) app.tool = Tool::Fill;
            // WASD moves the view; Shift moves it faster.
            Vec2 move{};
            if (ImGui::IsKeyDown(ImGuiKey_A)) move.x -= 1.0f;
            if (ImGui::IsKeyDown(ImGuiKey_D)) move.x += 1.0f;
            if (ImGui::IsKeyDown(ImGuiKey_W)) move.y -= 1.0f;
            if (ImGui::IsKeyDown(ImGuiKey_S)) move.y += 1.0f;
            if (move.x != 0.0f || move.y != 0.0f) {
                const float speed = (io.KeyShift ? 1800.0f : 600.0f) * m_dpi / m_camera.zoom; // screen pixels per second
                m_camera.center += move * (speed * io.DeltaTime);
            }
        }
        const float step = io.KeyShift ? app.settings().gridSize : 1.0f;
        Vec2 nudge{};
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) nudge.x -= step;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) nudge.x += step;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) nudge.y -= step;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) nudge.y += step;
        if ((nudge.x != 0.0f || nudge.y != 0.0f) && doc != nullptr && m_drag == Drag::None) doc->translateSelection(nudge);
        if (m_drag == Drag::Move && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            if (doc != nullptr && doc->inEdit()) doc->cancelEdit();
            m_drag = Drag::None;
        }
    }
    if (keyboard && ImGui::IsKeyPressed(ImGuiKey_F, false)) frameSelection(app);

    // Panning: middle button, right button in the select tool, Space + left, or the pan tool.
    const bool spaceHeld = keyboard && ImGui::IsKeyDown(ImGuiKey_Space);
    if (m_hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) ||
                      (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !isTileTool(app.tool)) ||
                      (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && (app.tool == Tool::Pan || spaceHeld)))) {
        m_drag = Drag::Pan;
        m_rightClick = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    }
    if (m_drag == Drag::Pan) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
            ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_camera.center -= Vec2{io.MouseDelta.x, io.MouseDelta.y} * (m_dpi / m_camera.zoom);
        } else {
            m_drag = Drag::None;
            // A right click that did not drag: the menu of what is under the mouse.
            const float moved = io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right];
            if (m_rightClick && moved < io.MouseDragThreshold * io.MouseDragThreshold && doc != nullptr && !playing) {
                openContextMenu(app, scene, world);
            }
        }
        m_rightClick = m_drag == Drag::Pan && m_rightClick;
        return;
    }

    const editor::LayerViews views = layerViews(app, scene);
    // Tile painting.
    if (isTileTool(app.tool) && !playing && doc != nullptr) {
        const Entity map = selectedTilemap(app);
        // The cell under the mouse where the tilemap's layer is drawn (Parallax preview).
        const Vec2 cellPoint = map.isNull() ? world : views.toEntity(scene, map, world);
        const bool leftPress = m_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        const bool rightPress = m_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        if (!map.isNull() && (leftPress || rightPress)) {
            const editor::TileCoord cell = editor::tileAt(scene, map, cellPoint);
            const int tile = rightPress || app.tool == Tool::Erase ? -1 : app.paintTile;
            if (leftPress && io.KeyAlt) {
                const auto* tm = scene.tryGet<Tilemap>(map);
                if (cell.inside && tm->tileAt(cell.x, cell.y) >= 0) {
                    app.paintTile = tm->tileAt(cell.x, cell.y);
                    app.tool = Tool::Paint;
                }
            } else if (app.tool == Tool::Fill) {
                if (cell.inside) doc->floodFillTiles(map, cell.x, cell.y, tile);
            } else if (app.tool == Tool::Rectangle) {
                m_drag = Drag::TileRect;
                m_painted = tile < 0;
                m_rectStartX = cell.x;
                m_rectStartY = cell.y;
            } else {
                m_drag = Drag::Paint;
                m_painted = rightPress || app.tool == Tool::Erase; // erasing stroke
                doc->beginEdit(m_painted ? "Erase Tiles" : "Paint Tiles");
                m_lastPaintX = cell.x;
                m_lastPaintY = cell.y;
                doc->setTile(map, cell.x, cell.y, m_painted ? -1 : app.paintTile);
            }
        }
        if (m_drag == Drag::Paint) {
            const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right);
            if (down && !map.isNull()) {
                const editor::TileCoord cell = editor::tileAt(scene, map, cellPoint);
                if (cell.x != m_lastPaintX || cell.y != m_lastPaintY) {
                    forEachCellOnLine(m_lastPaintX, m_lastPaintY, cell.x, cell.y, [&](int x, int y) {
                        doc->setTile(map, x, y, m_painted ? -1 : app.paintTile);
                    });
                    m_lastPaintX = cell.x;
                    m_lastPaintY = cell.y;
                }
            } else {
                doc->endEdit();
                m_drag = Drag::None;
            }
        }
        if (m_drag == Drag::TileRect) {
            const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right);
            if (!down) {
                if (!map.isNull()) {
                    const editor::TileCoord cell = editor::tileAt(scene, map, cellPoint);
                    doc->fillTiles(map, m_rectStartX, m_rectStartY, cell.x, cell.y, m_painted ? -1 : app.paintTile);
                }
                m_drag = Drag::None;
            } else if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                m_drag = Drag::None;
            }
        }
        return;
    }

    // Selection and moving.
    const float handle = 10.0f * m_dpi / m_camera.zoom;
    if (m_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && app.tool == Tool::Select) {
        const auto hits = editor::pickAll(scene, world, handle, &views);
        Entity hit = hits.empty() ? kNullEntity : hits.front();
        // Clicking the same spot again cycles through what is under the mouse.
        const ImVec2 last = worldToScreen(m_lastClickWorld, origin);
        const bool sameSpot = std::abs(last.x - mouse.x) < 3.0f && std::abs(last.y - mouse.y) < 3.0f;
        if (sameSpot && hits.size() > 1) {
            const auto current = std::find(hits.begin(), hits.end(), app.primarySelection());
            if (current != hits.end()) hit = *(std::next(current) == hits.end() ? hits.begin() : std::next(current));
        }
        m_lastClickWorld = world;
        if (io.KeyCtrl || io.KeyShift) {
            if (!hit.isNull()) app.select(hit, io.KeyCtrl ? editor::SelectMode::Toggle : editor::SelectMode::Add);
            else {
                m_drag = Drag::Marquee;
                m_dragStartScreen = mouse;
            }
        } else if (hit.isNull()) {
            app.select(kNullEntity);
            m_drag = Drag::Marquee;
            m_dragStartScreen = mouse;
        } else {
            const auto selected = app.selection();
            if (std::find(selected.begin(), selected.end(), hit) == selected.end()) app.select(hit);
            m_drag = Drag::Move;
            m_dragStartWorld = world;
            m_dragApplied = {};
            m_dragStartScreen = mouse;
            m_painted = false; // used as "the move has started" for moves
        }
    }
    if (m_drag == Drag::Move) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const float moved = std::abs(mouse.x - m_dragStartScreen.x) + std::abs(mouse.y - m_dragStartScreen.y);
            if (!m_painted && moved > 3.0f) {
                m_painted = true;
                if (!playing && doc != nullptr) doc->beginEdit("Move");
            }
            if (m_painted) {
                // With the Parallax preview, the move in the layer's own world of what was clicked.
                const Entity grabbed = app.primarySelection();
                Vec2 delta = views.toEntity(scene, grabbed, world) - views.toEntity(scene, grabbed, m_dragStartWorld);
                // Snapping moves by whole grid steps, so entities keep their
                // place within a cell (sprites centred on tiles stay centred).
                if (app.settings().snapToGrid && !io.KeyAlt) delta = editor::snapToGrid(delta, app.settings().gridSize);
                const Vec2 step = delta - m_dragApplied;
                if (step.x != 0.0f || step.y != 0.0f) {
                    if (playing) {
                        for (const Entity e : app.selection()) {
                            if (scene.tryGet<Transform>(e) != nullptr) scene.setWorldPosition(e, scene.worldPosition(e) + step);
                        }
                    } else if (doc != nullptr) {
                        doc->translateSelection(step);
                    }
                    m_dragApplied = delta;
                }
            }
        } else {
            if (m_painted && !playing && doc != nullptr && doc->inEdit()) doc->endEdit();
            m_drag = Drag::None;
        }
    }
    if (m_drag == Drag::Marquee && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const Vec2 a = screenToWorld(m_dragStartScreen, origin);
        const Rect rect{std::min(a.x, world.x), std::min(a.y, world.y), std::abs(world.x - a.x), std::abs(world.y - a.y)};
        if (rect.w > 1.0f || rect.h > 1.0f) {
            const auto inside = editor::entitiesInside(scene, rect, handle, &views);
            if (io.KeyShift || io.KeyCtrl) {
                for (const Entity e : inside) app.select(e, editor::SelectMode::Add);
            } else if (doc != nullptr) {
                if (playing) {
                    app.select(kNullEntity);
                    for (const Entity e : inside) app.select(e, editor::SelectMode::Add);
                } else {
                    doc->setSelection(inside);
                }
            }
        }
        m_drag = Drag::None;
    }
    (void)size;
}

void ViewportPanel::drawOverlays(StudioApp& app, Scene& scene, ImVec2 origin, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto& s = app.settings();
    const Vec2 topLeft = screenToWorld(origin, origin);
    const Vec2 bottomRight = screenToWorld({origin.x + size.x, origin.y + size.y}, origin);

    // Grid.
    const float spacing = s.gridSize * m_camera.zoom / m_dpi;
    if (s.showGrid && spacing >= 6.0f) {
        const ImU32 line = color(255, 255, 255, spacing >= 16.0f ? 34 : 18);
        const float x0 = std::floor(topLeft.x / s.gridSize) * s.gridSize;
        for (float x = x0; x <= bottomRight.x; x += s.gridSize) {
            const float sx = worldToScreen({x, 0}, origin).x;
            dl->AddLine({sx, origin.y}, {sx, origin.y + size.y}, line);
        }
        const float y0 = std::floor(topLeft.y / s.gridSize) * s.gridSize;
        for (float y = y0; y <= bottomRight.y; y += s.gridSize) {
            const float sy = worldToScreen({0, y}, origin).y;
            dl->AddLine({origin.x, sy}, {origin.x + size.x, sy}, line);
        }
    }
    // World axes.
    const ImVec2 zero = worldToScreen({0, 0}, origin);
    dl->AddLine({zero.x, origin.y}, {zero.x, origin.y + size.y}, color(120, 200, 120, 60));
    dl->AddLine({origin.x, zero.y}, {origin.x + size.x, zero.y}, color(220, 110, 110, 60));

    const auto screenRect = [&](const Rect& r) {
        return std::pair{worldToScreen(r.position(), origin), worldToScreen({r.right(), r.bottom()}, origin)};
    };
    // An entity's rectangle where its layer is drawn (the Parallax preview moves and scales layers).
    const editor::LayerViews views = layerViews(app, scene);
    const auto layerRect = [&](Entity e, const Rect& r) {
        const Vec2 a = views.fromEntity(scene, e, r.position());
        const Vec2 b = views.fromEntity(scene, e, {r.right(), r.bottom()});
        return std::pair{worldToScreen(a, origin), worldToScreen(b, origin)};
    };

    // Kill plane.
    if (scene.settings().killPlaneY) {
        const float y = worldToScreen({0, *scene.settings().killPlaneY}, origin).y;
        dl->AddLine({origin.x, y}, {origin.x + size.x, y}, color(255, 80, 80, 140), 1.5f);
        dl->AddText({origin.x + 6.0f, y - ImGui::GetFontSize() - 2.0f}, color(255, 120, 120, 200), "kill plane");
    }

    // What each camera shows (at the start when not playing): its view,
    // turned and in its area of the screen; the selected one's dead zone
    // and bounds too (docs/cameras.md).
    if (const auto* project = app.project()) {
        const Vec2i res = project->manifest().settings.display.virtualResolution;
        const Vec2 screen{static_cast<float>(res.x), static_cast<float>(res.y)};
        const scene::WorldFilter world(scene);
        // selection() returns a copy: keep one, so find() walks one vector.
        const std::vector<Entity> selection = app.selection();
        int number = 0;
        for (const Entity e : scene.entities()) {
            const auto* cam = scene.tryGet<Camera>(e);
            if (cam == nullptr || scene.tryGet<Transform>(e) == nullptr || !world.inWorld(e)) continue;
            ++number;
            Camera shown = *cam;
            shown.zoom = cam->zoom > 0.0f ? cam->zoom : 1.0f;
            shown.shakeOffset = {};
            shown.shakeTurn = 0.0f;
            if (!app.playing() || !cam->placed) {
                Vec2 center = scene.worldPosition(e);
                if (const Entity followed = scene.findById(cam->follow);
                    !followed.isNull() && scene.tryGet<Transform>(followed) != nullptr) {
                    center = scene.worldPosition(followed);
                }
                shown.position = center + cam->offset;
            }
            render::Camera2D view = render::cameraFrom(shown, screen);
            view.pixelSnap = false;
            const Rect area = view.area();
            const Vec2 corners[4] = {view.screenToWorld(area.position()), view.screenToWorld({area.right(), area.y}),
                                     view.screenToWorld({area.right(), area.bottom()}),
                                     view.screenToWorld({area.x, area.bottom()})};
            const ImU32 line = cam->enabled ? color(255, 255, 255, 90) : color(255, 255, 255, 40);
            const ImVec2 p0 = worldToScreen(corners[0], origin);
            dl->AddQuad(p0, worldToScreen(corners[1], origin), worldToScreen(corners[2], origin),
                        worldToScreen(corners[3], origin), line, 1.0f);
            std::string label = number == 1 ? "camera view" : std::format("camera view {}", number);
            if (!cam->enabled) label += " (off)";
            if (area.w < screen.x || area.h < screen.y) {
                label += std::format(" ({:.0f}x{:.0f} of the screen)", area.w, area.h);
            }
            dl->AddText({p0.x + 4.0f, p0.y + 2.0f}, color(255, 255, 255, 120), label.c_str());
            if (std::find(selection.begin(), selection.end(), e) == selection.end()) continue;
            if (cam->deadZone.x > 0.0f || cam->deadZone.y > 0.0f) {
                const auto [a, b] = screenRect(Rect::fromCenter(shown.position - cam->offset, cam->deadZone));
                dl->AddRect(a, b, color(120, 220, 255, 150), 0.0f, 1.0f);
                dl->AddText({a.x + 3.0f, a.y + 1.0f}, color(120, 220, 255, 180), "dead zone");
            }
            if (!cam->bounds.empty()) {
                const auto [a, b] = screenRect(cam->bounds);
                dl->AddRect(a, b, color(255, 170, 60, 170), 0.0f, 1.5f);
                dl->AddText({a.x + 4.0f, b.y - ImGui::GetFontSize() - 2.0f}, color(255, 170, 60, 200), "camera bounds");
            }
        }
    }

    // Colliders.
    if (s.showColliders) {
        const scene::WorldFilter world(scene);
        std::vector<ImVec2> points;
        for (const Entity e : scene.entities()) {
            if (!world.inWorld(e)) continue;
            for (const scene::ColliderOutline& line : scene::colliderOutlines(scene, e)) {
                const ImU32 lineColor = line.isTrigger ? color(255, 220, 40, 200) : color(60, 230, 90, 200);
                if (line.box) {
                    const auto [a, b] = screenRect(*line.box);
                    dl->AddRect(a, b, lineColor);
                    continue;
                }
                points.clear();
                for (const Vec2 p : line.points)
                    points.push_back(worldToScreen(p, origin));
                dl->AddPolyline(points.data(), static_cast<int>(points.size()), lineColor, 1.0f, ImDrawFlags_Closed);
                if (line.middle) dl->AddLine(points.front(), worldToScreen(*line.middle, origin), lineColor);
            }
        }
    }

    // Hover and selection.
    const float handle = 10.0f * m_dpi / m_camera.zoom;
    const Vec2 mouseWorld = screenToWorld(ImGui::GetMousePos(), origin);
    if (m_hovered && app.tool == Tool::Select && m_drag == Drag::None) {
        const Entity hover = editor::pick(scene, mouseWorld, handle, &views);
        if (!hover.isNull()) {
            const auto [a, b] = layerRect(hover, editor::entityBounds(scene, hover, handle));
            dl->AddRect(a, b, color(255, 255, 255, 110));
        }
    }
    for (const Entity e : app.selection()) {
        const Rect bounds = editor::entityBounds(scene, e, handle);
        if (bounds.empty()) continue;
        const auto [a, b] = layerRect(e, bounds);
        dl->AddRect({a.x - 1, a.y - 1}, {b.x + 1, b.y + 1}, color(80, 170, 255, 255), 0.0f, 2.0f);
        const ImVec2 p = worldToScreen(views.fromEntity(scene, e, scene.worldPosition(e)), origin);
        dl->AddLine({p.x - 5, p.y}, {p.x + 5, p.y}, color(80, 170, 255, 255));
        dl->AddLine({p.x, p.y - 5}, {p.x, p.y + 5}, color(80, 170, 255, 255));
    }

    // The selected lights' reach, a spotlight's cone, and the outlines the
    // selected shadow casters stop light with (docs/lighting.md#in-studio).
    for (const Entity e : app.selection()) {
        if (scene.tryGet<Transform>(e) == nullptr) continue;
        const Transform placed = scene.worldTransform(e);
        const auto at = [&](Vec2 world) { return worldToScreen(views.fromEntity(scene, e, world), origin); };
        if (const auto* light = scene.tryGet<Light>(e); light != nullptr) {
            const Vec2 centre = placed.position + light->offset;
            const ImVec2 c = at(centre);
            const auto* sprite = scene.tryGet<Sprite>(e);
            float degrees = light->angle + placed.rotation;
            if ((sprite != nullptr && sprite->flipX) != (placed.scale.x < 0.0f)) degrees = 180.0f - degrees;
            const float turn = degrees * 3.14159265f / 180.0f;
            const ImU32 lightLine = color(255, 225, 120, light->enabled ? 190 : 80);
            if (light->kind == "sun") {
                // Which way its light falls.
                const ImVec2 tip{c.x + std::cos(turn) * 48.0f, c.y + std::sin(turn) * 48.0f};
                dl->AddLine(c, tip, lightLine, 2.0f);
                dl->AddCircleFilled(tip, 4.0f, lightLine);
                dl->AddText({c.x + 6.0f, c.y + 4.0f}, lightLine, "sunlight falls this way");
            } else if (light->radius > 0.0f) {
                const ImVec2 edge = at(centre + Vec2{light->radius, 0.0f});
                const float r = std::hypot(edge.x - c.x, edge.y - c.y);
                if (light->cone >= 360.0f) {
                    dl->AddCircle(c, r, lightLine, 0, 1.0f);
                } else {
                    const float half = light->cone * 0.5f * 3.14159265f / 180.0f;
                    dl->PathLineTo(c);
                    dl->PathArcTo(c, r, turn - half, turn + half);
                    dl->PathLineTo(c);
                    dl->PathStroke(lightLine, 1.5f);
                }
                if (light->size > 0.0f) {
                    // How big the light itself is: the larger, the softer its shadows' edges.
                    const ImVec2 rim = at(centre + Vec2{light->size * 0.5f, 0.0f});
                    dl->AddCircle(c, std::max(2.0f, std::hypot(rim.x - c.x, rim.y - c.y)), lightLine);
                }
            }
        }
        if (const auto* caster = scene.tryGet<ShadowCaster>(e); caster != nullptr) {
            const ImU32 casterLine = color(150, 120, 255, caster->enabled ? 220 : 90);
            for (const render::Outline& loop : render::shadowOutlines(scene, e, app.textures(), app.tilesets())) {
                std::vector<ImVec2> points;
                points.reserve(loop.size());
                for (const Vec2 p : loop)
                    points.push_back(at(p));
                dl->AddPolyline(points.data(), static_cast<int>(points.size()), casterLine, 1.5f, ImDrawFlags_Closed);
            }
        }
    }

    // Tile cursor, and what the tiles of the selected tilemap are.
    if (isTileTool(app.tool) && !app.playing()) {
        const Entity map = selectedTilemap(app);
        if (!map.isNull()) {
            const auto* tm = scene.tryGet<Tilemap>(map);
            if (const project::Tileset* tileset = tm->solid ? app.tilesetFor(tm->tileset, tm->tileSize) : nullptr) {
                const Vec2 o = scene.worldPosition(map);
                for (int y = 0; y < tm->height; ++y) {
                    for (int x = 0; x < tm->width; ++x) {
                        const int tile = tm->tileAt(x, y);
                        if (tile < 0) continue;
                        const auto& info = tileset->info(tile);
                        if (info.isDefault()) continue;
                        const Rect r{o.x + static_cast<float>(x) * tm->tileSize.x, o.y + static_cast<float>(y) * tm->tileSize.y,
                                     tm->tileSize.x, tm->tileSize.y};
                        const auto [a, b] = layerRect(map, r);
                        ui::drawTileMarker(dl, a, b, info);
                    }
                }
            }
        }
        if (m_drag == Drag::TileRect && !map.isNull()) {
            const auto* tm = scene.tryGet<Tilemap>(map);
            const editor::TileCoord cell = editor::tileAt(scene, map, views.toEntity(scene, map, mouseWorld));
            const Vec2 o = scene.worldPosition(map);
            const int x0 = std::clamp(std::min(m_rectStartX, cell.x), 0, tm->width - 1);
            const int x1 = std::clamp(std::max(m_rectStartX, cell.x), 0, tm->width - 1);
            const int y0 = std::clamp(std::min(m_rectStartY, cell.y), 0, tm->height - 1);
            const int y1 = std::clamp(std::max(m_rectStartY, cell.y), 0, tm->height - 1);
            const Rect r{o.x + static_cast<float>(x0) * tm->tileSize.x, o.y + static_cast<float>(y0) * tm->tileSize.y,
                         static_cast<float>(x1 - x0 + 1) * tm->tileSize.x, static_cast<float>(y1 - y0 + 1) * tm->tileSize.y};
            const auto [a, b] = layerRect(map, r);
            dl->AddRectFilled(a, b, m_painted ? color(255, 90, 90, 50) : color(255, 220, 60, 50));
            dl->AddRect(a, b, m_painted ? color(255, 90, 90) : color(255, 220, 60), 0.0f, 2.0f);
        }
        if (map.isNull()) {
            dl->AddText({origin.x + 10.0f, origin.y + 10.0f}, color(255, 200, 120),
                        "Select a tilemap (Explorer) to paint tiles. Its palette is in Properties.");
        } else if (m_hovered) {
            const editor::TileCoord cell = editor::tileAt(scene, map, views.toEntity(scene, map, mouseWorld));
            if (cell.inside) {
                const auto* tm = scene.tryGet<Tilemap>(map);
                const Vec2 o = scene.worldPosition(map);
                const Rect r{o.x + static_cast<float>(cell.x) * tm->tileSize.x, o.y + static_cast<float>(cell.y) * tm->tileSize.y,
                             tm->tileSize.x, tm->tileSize.y};
                const auto [a, b] = layerRect(map, r);
                dl->AddRect(a, b, app.tool == Tool::Erase ? color(255, 90, 90) : color(255, 220, 60), 0.0f, 2.0f);
            }
            const auto* tm = scene.tryGet<Tilemap>(map);
            const auto [a, b] = layerRect(map, tm->worldBounds(scene.worldPosition(map)));
            dl->AddRect(a, b, color(255, 220, 60, 80));
        }
    }

    // Marquee.
    if (m_drag == Drag::Marquee) {
        const ImVec2 m = ImGui::GetMousePos();
        dl->AddRectFilled(m_dragStartScreen, m, color(80, 170, 255, 40));
        dl->AddRect(m_dragStartScreen, m, color(80, 170, 255, 180));
    }

    // Mouse position.
    if (m_hovered) {
        const std::string text = std::format("{:.0f}, {:.0f}", mouseWorld.x, mouseWorld.y);
        dl->AddText({origin.x + size.x - ImGui::CalcTextSize(text.c_str()).x - 8.0f, origin.y + size.y - ImGui::GetFontSize() - 6.0f},
                    color(200, 205, 215, 200), text.c_str());
    }
    if (app.playing()) {
        dl->AddRect(origin, {origin.x + size.x, origin.y + size.y}, color(255, 150, 50, 200), 0.0f, 2.0f);
    }
}

} // namespace px::studio
