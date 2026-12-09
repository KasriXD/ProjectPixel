// Cameras 2.0 (Milestone 40, docs/cameras.md): zoom, turning, several
// cameras in areas of the screen, shaking, follow settings (offset, dead
// zone, smoothing, look-ahead, bounds), the world's zoom per kind of screen,
// the script API and cameras over the network.
#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/net/Bytes.hpp"
#include "px/net/Protocol.hpp"
#include "px/net/Replication.hpp"
#include "px/project/Project.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/TextureCache.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/runtime/Movement.hpp"
#include "px/runtime/TickBlend.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"
#include "px/scripting/ScriptLibrary.hpp"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;

namespace {

// Keeps what is drawn, and where drawing was limited to.
class Recording final : public render::IRenderer2D {
public:
    std::vector<render::SpriteDraw> sprites;
    std::vector<std::pair<Rect, Color>> fills;
    std::vector<std::optional<Rect>> clips;
    render::TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override { return ++m_next; }
    void destroyTexture(render::TextureHandle) override {}
    Vec2i textureSize(render::TextureHandle) const override { return {16, 16}; }
    void beginFrame(Color) override {}
    void drawSprite(const render::SpriteDraw& draw) override { sprites.push_back(draw); }
    void fillRect(const Rect& r, Color c) override { fills.push_back({r, c}); }
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}
    void setClip(std::optional<Rect> area) override { clips.push_back(area); }

private:
    render::TextureHandle m_next = 0;
};

Entity addThing(Scene& scene, const char* name, Vec2 at) {
    const Entity e = scene.createEntity(name);
    scene.set(e, Transform{at});
    return e;
}

Entity addCamera(Scene& scene, const char* name, Camera camera, Vec2 at = {}) {
    const Entity e = addThing(scene, name, at);
    scene.set(e, camera);
    return e;
}

Guid idOf(const Scene& scene, Entity e) { return scene.get<EntityInfo>(e).id; }

runtime::CameraStep step(float dt, float time = 0.0f, Rect bounds = {}) {
    runtime::CameraStep s;
    s.viewSize = {320.0f, 180.0f};
    s.dt = dt;
    s.time = time;
    s.bounds = bounds;
    return s;
}

std::string projectJson(std::string_view display) {
    return std::string(R"({"format": "px.project", "formatVersion": 2, "name": "Views",
  "id": "eeeeeeee-0000-4000-8000-000000000001", "startScene": "eeeeeeee-0000-4000-8000-000000000002",
  "settings": {"display": {"virtualResolution": [320, 180])") +
           std::string(display) + R"(}},
  "assets": [{"id": "eeeeeeee-0000-4000-8000-000000000002", "type": "scene", "path": "scenes/main.scene.json"}]})";
}

const assets::AssetId kScriptId{Guid(0xCA3, 1)};

std::unique_ptr<runtime::GameSession> withScript(Scene scene, const std::string& source) {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    if (auto added = library->add(kScriptId, "scripts/rules.luau", source); !added) {
        throw std::runtime_error(added.error().message);
    }
    Scripts scripts;
    scripts.items.push_back({kScriptId, {}});
    const Entity rules = scene.createEntity("Rules");
    scene.set(rules, scripts);
    project::ProjectManifest m;
    m.name = "Views";
    m.settings.tickRate = 60;
    auto session = runtime::GameSession::create(m, std::move(scene), library);
    if (!session) throw std::runtime_error(session.error().message);
    return std::move(session.value());
}

} // namespace

TEST_CASE("Cameras: following with an offset, a dead zone, smoothing and look-ahead") {
    Scene scene;
    const Entity hero = addThing(scene, "Hero", {100.0f, 50.0f});
    Camera plain;
    plain.follow = idOf(scene, hero);
    plain.offset = {0.0f, -20.0f};
    const Entity a = addCamera(scene, "Plain", plain);

    Camera boxed = plain;
    boxed.offset = {};
    boxed.deadZone = {40.0f, 20.0f};
    const Entity b = addCamera(scene, "Dead zone", boxed);

    Camera soft = plain;
    soft.offset = {};
    soft.smoothing = 0.25f;
    const Entity c = addCamera(scene, "Smooth", soft);

    Camera ahead = plain;
    ahead.offset = {};
    ahead.lookAhead = {60.0f, 0.0f};
    const Entity d = addCamera(scene, "Ahead", ahead);

    // The first placement: right on the target (plus the offset), even when smoothing.
    runtime::updateCameras(scene, step(0.0f));
    CHECK(scene.get<Camera>(a).position == Vec2{100.0f, 30.0f});
    CHECK(scene.get<Camera>(b).position == Vec2{100.0f, 50.0f});
    CHECK(scene.get<Camera>(c).position == Vec2{100.0f, 50.0f});
    CHECK(scene.get<Camera>(d).position == Vec2{100.0f, 50.0f});

    // A small step inside the dead zone moves nothing; past it, the view keeps the target at its edge.
    scene.get<Transform>(hero).position = {115.0f, 50.0f};
    runtime::updateCameras(scene, step(1.0f / 60.0f));
    CHECK(scene.get<Camera>(a).position.x == 115.0f);
    CHECK(scene.get<Camera>(b).position.x == 100.0f);
    scene.get<Transform>(hero).position = {150.0f, 50.0f};
    runtime::updateCameras(scene, step(1.0f / 60.0f));
    CHECK(scene.get<Camera>(b).position.x == doctest::Approx(130.0f)); // 150 - 40 / 2

    // Smoothing: part of the way each step, closer every time, never past.
    const float first = scene.get<Camera>(c).position.x;
    CHECK(first > 100.0f);
    CHECK(first < 150.0f);
    for (int i = 0; i < 120; ++i)
        runtime::updateCameras(scene, step(1.0f / 60.0f));
    CHECK(scene.get<Camera>(c).position.x == doctest::Approx(150.0f).epsilon(0.001));

    // Look-ahead: running right, the view goes ahead of the hero; standing, it stays ahead.
    for (int i = 0; i < 60; ++i) {
        scene.get<Transform>(hero).position.x += 2.0f;
        runtime::updateCameras(scene, step(1.0f / 60.0f));
    }
    const Vec2 heroAt = scene.get<Transform>(hero).position;
    CHECK(scene.get<Camera>(d).position.x > heroAt.x + 50.0f);
    CHECK(scene.get<Camera>(d).position.x <= heroAt.x + 60.0f);
    for (int i = 0; i < 30; ++i)
        runtime::updateCameras(scene, step(1.0f / 60.0f));
    CHECK(scene.get<Camera>(d).position.x > heroAt.x + 50.0f);
    // Turning back: over about half a second, to the other side.
    for (int i = 0; i < 90; ++i) {
        scene.get<Transform>(hero).position.x -= 2.0f;
        runtime::updateCameras(scene, step(1.0f / 60.0f));
    }
    CHECK(scene.get<Camera>(d).position.x < scene.get<Transform>(hero).position.x - 50.0f);
}

TEST_CASE("Cameras: kept inside bounds, their own or the level's, by the part of the screen they show") {
    Scene scene;
    const Entity hero = addThing(scene, "Hero", {5.0f, 5.0f});
    Camera full;
    full.follow = idOf(scene, hero);
    const Entity a = addCamera(scene, "Full", full);
    Camera own = full;
    own.bounds = {-100.0f, -100.0f, 1000.0f, 1000.0f};
    const Entity b = addCamera(scene, "Own bounds", own);
    Camera half = full;
    half.area = {0.0f, 0.0f, 0.5f, 1.0f}; // a 160 x 180 view
    const Entity c = addCamera(scene, "Half", half);
    Camera zoomed = full;
    zoomed.zoom = 2.0f; // 160 x 90 of the world
    const Entity d = addCamera(scene, "Zoomed", zoomed);
    Camera turned = full;
    turned.rotation = 90.0f; // 180 wide and 320 tall in the world
    const Entity t = addCamera(scene, "Turned", turned);
    Camera loose = full;
    loose.clampToBounds = false;
    const Entity e = addCamera(scene, "Loose", loose);

    const Rect level{0.0f, 0.0f, 640.0f, 400.0f};
    runtime::updateCameras(scene, step(0.0f, 0.0f, level));
    CHECK(scene.get<Camera>(a).position == Vec2{160.0f, 90.0f});
    CHECK(scene.get<Camera>(b).position == Vec2{60.0f, 5.0f}); // its own bounds: -100 + 160
    CHECK(scene.get<Camera>(c).position == Vec2{80.0f, 90.0f});
    CHECK(scene.get<Camera>(d).position == Vec2{80.0f, 45.0f});
    CHECK(scene.get<Camera>(t).position.x == doctest::Approx(90.0f));
    CHECK(scene.get<Camera>(t).position.y == doctest::Approx(160.0f));
    CHECK(scene.get<Camera>(e).position == Vec2{5.0f, 5.0f});

    // A world smaller than the view: centred on it.
    runtime::CameraStep small = step(0.0f, 0.0f, {0.0f, 0.0f, 100.0f, 400.0f});
    runtime::updateCameras(scene, small);
    CHECK(scene.get<Camera>(a).position.x == 50.0f);

    // The world's zoom on a phone (viewZoom) shows less of it, so the view can go nearer the edge.
    small = step(0.0f, 0.0f, level);
    small.viewZoom = 2.0f;
    runtime::updateCameras(scene, small);
    CHECK(scene.get<Camera>(a).position == Vec2{80.0f, 45.0f});
}

TEST_CASE("Cameras: shaking fades out, is the same wherever it is worked out, and a weaker one waits") {
    Camera cam;
    shakeCamera(cam, 8.0f, 0.5f, 10.0f);
    CHECK(cameraShakeLeft(cam, 10.0f) == doctest::Approx(0.5f));
    CHECK(cameraShakeLeft(cam, 10.25f) == doctest::Approx(0.25f));
    CHECK(cameraShakeLeft(cam, 11.0f) == 0.0f);
    // A weaker shake than what is left of this one is not noticed; a stronger one takes over.
    shakeCamera(cam, 2.0f, 1.0f, 10.1f);
    CHECK(cam.shake == 8.0f);
    shakeCamera(cam, 20.0f, 0.3f, 10.1f);
    CHECK(cam.shake == 20.0f);
    CHECK(cam.shakeStart == doctest::Approx(10.1f));
    // Nothing for nothing.
    Camera still;
    shakeCamera(still, 0.0f, 1.0f, 0.0f);
    shakeCamera(still, 5.0f, 0.0f, 0.0f);
    CHECK(still.shake == 0.0f);

    Scene scene;
    Camera shaking;
    shakeCamera(shaking, 6.0f, 0.5f, 1.0f);
    const Entity e = addCamera(scene, "Camera", shaking, {50.0f, 50.0f});
    Scene copy = scene;
    runtime::updateCameras(scene, step(0.0f, 1.1f));
    runtime::updateCameras(copy, step(0.0f, 1.1f));
    const Camera& c = scene.get<Camera>(e);
    CHECK((c.shakeOffset.x != 0.0f || c.shakeOffset.y != 0.0f));
    CHECK(c.shakeOffset == copy.get<Camera>(e).shakeOffset); // the same from the same time
    CHECK(std::abs(c.shakeOffset.x) <= 6.0f);
    CHECK(c.position == Vec2{50.0f, 50.0f}); // where it is placed does not shake
    // Drawn shaking, or not when the player turned it off.
    const render::Camera2D drawn = render::cameraFrom(c, {320.0f, 180.0f});
    CHECK(drawn.center == c.position + c.shakeOffset);
    CHECK(drawn.rotation == c.shakeTurn);
    const render::Camera2D calm = render::cameraFrom(c, {320.0f, 180.0f}, 1.0f, 0.0f);
    CHECK(calm.center == c.position);
    CHECK(calm.rotation == 0.0f);
    // Over: no shaking left.
    runtime::updateCameras(scene, step(0.0f, 2.0f));
    CHECK(scene.get<Camera>(e).shakeOffset == Vec2{});
    CHECK(scene.get<Camera>(e).shakeTurn == 0.0f);
}

TEST_CASE("Cameras: several drawn by order in their areas; the main one is the first enabled") {
    Scene scene;
    Camera off;
    off.enabled = false;
    addCamera(scene, "Off", off);
    Camera map;
    map.order = 1;
    map.area = {0.7f, 0.05f, 0.25f, 0.25f};
    map.zoom = 0.25f;
    map.background = {10, 20, 30, 255};
    map.border = {255, 255, 0, 255};
    map.borderWidth = 2.0f;
    addCamera(scene, "Map", map);
    Camera main;
    main.position = {500.0f, 200.0f};
    main.zoom = 2.0f;
    addCamera(scene, "Main", main);

    const Vec2 screen{320.0f, 180.0f};
    const render::Camera2D first = render::cameraForScene(scene, screen);
    CHECK(first.zoom == 0.25f); // the map comes first in the scene
    const auto cameras = render::camerasForScene(scene, screen, 1.5f);
    REQUIRE(cameras.size() == 2);
    CHECK(cameras[0].center == Vec2{500.0f, 200.0f}); // order 0 first
    CHECK(cameras[0].zoom == 3.0f);                   // its zoom times the world's zoom
    CHECK(cameras[0].area() == Rect{0.0f, 0.0f, 320.0f, 180.0f});
    // Areas on whole game pixels: 0.7 * 320 = 224, 0.05 * 180 = 9, (0.95 - 0.7) * 320 = 80, 54 - 9 = 45.
    CHECK(cameras[1].area() == Rect{224.0f, 9.0f, 80.0f, 45.0f});
    CHECK(cameras[1].background == Color{10, 20, 30, 255});
    // The view's middle is the middle of its area (on a whole game pixel).
    const Vec2 middle = cameras[1].worldToScreen(cameras[1].center);
    CHECK(middle.x == 264.0f);
    CHECK(std::abs(middle.y - 31.5f) <= 0.5f);

    // None: one default camera for the whole screen.
    Scene empty;
    const auto none = render::camerasForScene(empty, screen);
    REQUIRE(none.size() == 1);
    CHECK(none[0].area() == Rect{0.0f, 0.0f, 320.0f, 180.0f});

    // Drawing: the map camera is limited to its area and filled first; the main one is not limited.
    Recording r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache textures(r, files, registry);
    render::renderScene(scene, cameras, screen, r, textures);
    REQUIRE(r.clips.size() == 2);
    CHECK(r.clips[0] == Rect{224.0f, 9.0f, 80.0f, 45.0f});
    CHECK_FALSE(r.clips[1].has_value());
    REQUIRE(r.fills.size() == 5);
    CHECK(r.fills[0].first == Rect{224.0f, 9.0f, 80.0f, 45.0f});
    // Then its frame, inside its area.
    CHECK(r.fills[1].first == Rect{224.0f, 9.0f, 80.0f, 2.0f});
    CHECK(r.fills[2].first == Rect{224.0f, 52.0f, 80.0f, 2.0f});
    CHECK(r.fills[3].first == Rect{224.0f, 11.0f, 2.0f, 41.0f});
    CHECK(r.fills[4].first == Rect{302.0f, 11.0f, 2.0f, 41.0f});
    CHECK(r.fills[4].second == Color{255, 255, 0, 255});
    // One camera for the whole screen: drawn as before, never limited.
    Recording plain;
    render::renderScene(scene, render::cameraForScene(empty, screen), plain, textures);
    CHECK(plain.clips.empty());
}

TEST_CASE("Cameras: a turned view turns the world around its middle, and back") {
    render::Camera2D camera;
    camera.center = {100.0f, 100.0f};
    camera.viewport = {320.0f, 180.0f};
    camera.pixelSnap = false;
    const Vec2 unturned = camera.worldToScreen({130.0f, 90.0f});
    CHECK(unturned == Vec2{190.0f, 80.0f});
    camera.rotation = 90.0f; // turned clockwise: the world turns the other way
    CHECK(camera.turned());
    const Vec2 right = camera.worldToScreen({130.0f, 100.0f}); // 30 to the right of the middle
    CHECK(right.x == doctest::Approx(160.0f));
    CHECK(right.y == doctest::Approx(60.0f)); // now 30 above it
    for (const Vec2 p : {Vec2{130.0f, 90.0f}, Vec2{-50.0f, 400.0f}, Vec2{100.0f, 100.0f}}) {
        const Vec2 back = camera.screenToWorld(camera.worldToScreen(p));
        CHECK(back.x == doctest::Approx(p.x));
        CHECK(back.y == doctest::Approx(p.y));
    }
    // What a turned view shows: a box around the whole turned view (180 wide, 320 tall here).
    const Rect seen = camera.visibleWorldRect();
    CHECK(seen.w == doctest::Approx(180.0f));
    CHECK(seen.h == doctest::Approx(320.0f));
    camera.rotation = 30.0f;
    const Rect around = camera.visibleWorldRect();
    for (const Vec2 corner : {Vec2{0.0f, 0.0f}, Vec2{320.0f, 0.0f}, Vec2{0.0f, 180.0f}, Vec2{320.0f, 180.0f}}) {
        const Vec2 w = camera.screenToWorld(corner);
        CHECK(w.x >= around.left() - 0.01f);
        CHECK(w.x <= around.right() + 0.01f);
        CHECK(w.y >= around.top() - 0.01f);
        CHECK(w.y <= around.bottom() + 0.01f);
    }

    // Sprites and tiles seen through it are turned the other way.
    Scene scene;
    Camera cam;
    cam.rotation = 20.0f;
    addCamera(scene, "Camera", cam);
    const Entity thing = addThing(scene, "Thing", {10.0f, 0.0f});
    scene.get<Transform>(thing).rotation = 5.0f;
    Sprite sprite;
    sprite.size = {16.0f, 16.0f};
    scene.set(thing, sprite);
    const Entity level = addThing(scene, "Level", {});
    Tilemap map;
    map.width = 2;
    map.height = 1;
    map.tiles = {0, 0};
    scene.set(level, map);
    Recording r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache textures(r, files, registry);
    render::renderScene(scene, render::cameraForScene(scene, {320.0f, 180.0f}), r, textures);
    REQUIRE(r.sprites.size() == 3);
    for (const auto& draw : r.sprites) {
        const bool isThing = draw.dest.w == 16.0f && draw.rotation != -20.0f;
        CHECK(draw.rotation == doctest::Approx(isThing ? -15.0f : -20.0f));
    }
}

TEST_CASE("Cameras: new settings saved only when changed; checked when loaded") {
    Scene scene;
    Camera plain;
    addCamera(scene, "Plain", plain);
    const std::string written = project::serializeScene(scene);
    const std::string json = written.substr(written.find("\"Camera\""));
    for (const char* field : {"rotation", "offset", "deadZone", "smoothing", "lookAhead", "bounds", "enabled", "order",
                              "area", "background", "border", "borderWidth", "shake", "position"}) {
        CHECK_MESSAGE(json.find(std::string("\"") + field + "\"") == std::string::npos, field);
    }

    Scene changed;
    Camera all;
    all.rotation = 12.5f;
    all.offset = {4.0f, -8.0f};
    all.deadZone = {32.0f, 16.0f};
    all.smoothing = 0.2f;
    all.lookAhead = {40.0f, 0.0f};
    all.bounds = {0.0f, 0.0f, 800.0f, 600.0f};
    all.enabled = false;
    all.order = 3;
    all.area = {0.5f, 0.0f, 0.5f, 0.5f};
    all.background = {1, 2, 3, 255};
    all.shake = 9.0f; // runtime only: not saved
    const Entity e = addCamera(changed, "Changed", all);
    const std::string text = project::serializeScene(changed);
    CHECK(text.find("\"shake\"") == std::string::npos);
    auto loaded = project::parseScene(text, "views.scene.json");
    REQUIRE(loaded);
    const Camera& back = loaded->get<Camera>(loaded->findById(idOf(changed, e)));
    CHECK(back.rotation == 12.5f);
    CHECK(back.offset == all.offset);
    CHECK(back.deadZone == all.deadZone);
    CHECK(back.smoothing == doctest::Approx(0.2f));
    CHECK(back.lookAhead == all.lookAhead);
    CHECK(back.bounds == all.bounds);
    CHECK_FALSE(back.enabled);
    CHECK(back.order == 3);
    CHECK(back.area == all.area);
    CHECK(back.background == all.background);
    CHECK(back.shake == 0.0f);
    const auto cameraPart = [](const std::string& s) {
        const auto from = s.find("\"Camera\"");
        return s.substr(from, s.find('}', from) - from);
    };
    CHECK(cameraPart(project::serializeScene(loaded.value())) == cameraPart(text));

    // An area that does not fit on the screen, and bounds of a negative size, are refused.
    std::string bad = text;
    bad.replace(bad.find("\"area\""), 6, "\"area\"");
    const auto at = bad.find("[", bad.find("\"area\""));
    bad.replace(at, bad.find("]", at) - at + 1, "[0.8, 0, 0.5, 0.5]");
    auto refused = project::parseScene(bad, "views.scene.json");
    REQUIRE_FALSE(refused);
    CHECK(refused.error().message.find("area") != std::string::npos);
    std::string negative = text;
    const auto b = negative.find("[", negative.find("\"bounds\""));
    negative.replace(b, negative.find("]", b) - b + 1, "[0, 0, -5, 10]");
    CHECK_FALSE(project::parseScene(negative, "views.scene.json"));
}

TEST_CASE("Cameras: the world's zoom on phones and tablets in project.json") {
    auto plain = project::parseProjectManifest(projectJson(""), "project.json");
    REQUIRE(plain);
    CHECK(plain->settings.display.phoneWorldZoom == 1.0f);
    CHECK(plain->settings.display.tabletWorldZoom == 1.0f);
    CHECK(project::serializeProjectManifest(plain.value()).find("worldZoom") == std::string::npos);

    auto zoomed = project::parseProjectManifest(projectJson(R"(, "worldZoom": {"phones": 1.5})"), "project.json");
    REQUIRE(zoomed);
    CHECK(zoomed->settings.display.phoneWorldZoom == 1.5f);
    CHECK(zoomed->settings.display.tabletWorldZoom == 1.0f);
    const std::string text = project::serializeProjectManifest(zoomed.value());
    CHECK(text.find("\"phones\": 1.5") != std::string::npos);
    CHECK(text.find("\"tablets\"") == std::string::npos);
    auto again = project::parseProjectManifest(text, "project.json");
    REQUIRE(again);
    CHECK(again->settings.display.phoneWorldZoom == 1.5f);

    auto bad = project::parseProjectManifest(projectJson(R"(, "worldZoom": {"tablets": 9})"), "project.json");
    REQUIRE_FALSE(bad);
    CHECK(bad.error().message.find("worldZoom") != std::string::npos);
    CHECK(bad.error().message.find("between 0.5 and 4") != std::string::npos);
}

TEST_CASE("Cameras: scripts find the main camera and all of them, change them and shake them") {
    Scene scene;
    Camera off;
    off.enabled = false;
    addCamera(scene, "Spare", off);
    addCamera(scene, "Main", Camera{});
    const Entity note = scene.createEntity("Note");
    scene.set(note, Text{});
    auto s = withScript(std::move(scene), R"(
local Rules = {}
function Rules:Start()
    local main = Camera.main()
    local all = Camera.getAll()
    main:set("Camera", "zoom", 2)
    main:set("Camera", "rotation", 15)
    Camera.shake(5, 0.5)
    World.find("Note"):set("Text", "text", main.name .. " " .. #all .. " " .. all[1].name)
end
function Rules:Tick()
    if self.done then return end
    self.done = true
    local ok = pcall(Camera.shake, 5000)
    local ok2 = pcall(Camera.shake, 1, 30)
    local ok3 = pcall(Camera.shake, 1, 0.2, World.find("Note"))
    if ok or ok2 or ok3 then error("bad shakes were allowed") end
end
return Rules
)");
    s->tick();
    s->tick();
    CHECK(s->state().scriptErrors == 0);
    const Scene& w = s->scene();
    CHECK(w.get<Text>(w.findByName("Note")).text == "Main 2 Spare");
    const Camera& main = w.get<Camera>(w.findByName("Main"));
    CHECK(main.zoom == 2.0f);
    CHECK(main.rotation == 15.0f);
    CHECK(main.shake == 5.0f);
    CHECK(main.shakeLength == 0.5f);
    CHECK(w.get<Camera>(w.findByName("Spare")).shake == 0.0f); // only enabled cameras shake
}

TEST_CASE("Cameras over the network: settings and shakes replicate (protocol 12)") {
    CHECK(net::kProtocolVersion >= 12);
    Scene server;
    Camera cam;
    const Entity e = addCamera(server, "Camera", cam);
    Scene client = server;
    net::NetIdMap ids;
    ids.assignInitial(server);
    const net::WorldState before = net::captureWorld(server, ids, 1);

    Camera& changed = server.get<Camera>(e);
    changed.zoom = 1.5f;
    changed.rotation = -8.0f;
    changed.area = {0.0f, 0.5f, 1.0f, 0.5f};
    changed.order = 2;
    changed.enabled = false;
    changed.background = {5, 6, 7, 255};
    changed.border = {8, 9, 10, 255};
    changed.lookAhead = {30.0f, 0.0f};
    shakeCamera(changed, 7.0f, 0.4f, 2.0f);
    changed.position = {999.0f, 999.0f}; // where it is drawn is each device's own
    const net::WorldState after = net::captureWorld(server, ids, 2);
    net::ByteWriter w;
    net::writeWorldDelta(w, before, after);
    net::ByteReader r(w.data());
    auto state = net::readWorldDelta(r, before);
    REQUIRE(state);
    net::SceneReplica replica(client);
    replica.apply(state.value());
    const Camera& got = client.get<Camera>(client.findById(idOf(server, e)));
    CHECK(got.zoom == 1.5f);
    CHECK(got.rotation == -8.0f);
    CHECK(got.area == changed.area);
    CHECK(got.order == 2);
    CHECK_FALSE(got.enabled);
    CHECK(got.background == changed.background);
    CHECK(got.border == changed.border);
    CHECK(got.lookAhead == changed.lookAhead);
    CHECK(got.shake == 7.0f);
    CHECK(got.shakeLength == doctest::Approx(0.4f));
    CHECK(got.shakeStart == doctest::Approx(2.0f));
    CHECK(got.position != changed.position);
}

TEST_CASE("Cameras between ticks: zoom and turn blend too (smooth movement)") {
    Scene scene;
    Camera cam;
    cam.position = {0.0f, 0.0f};
    cam.zoom = 1.0f;
    cam.rotation = 350.0f;
    const Entity e = addCamera(scene, "Camera", cam);
    runtime::TickBlend blend;
    blend.remember(scene);
    Camera& now = scene.get<Camera>(e);
    now.position = {10.0f, 0.0f};
    now.zoom = 2.0f;
    now.rotation = 10.0f;
    blend.apply(scene, 0.5f);
    CHECK(scene.get<Camera>(e).position.x == doctest::Approx(5.0f));
    CHECK(scene.get<Camera>(e).zoom == doctest::Approx(1.5f));
    CHECK(std::fmod(scene.get<Camera>(e).rotation + 360.0f, 360.0f) == doctest::Approx(0.0f).epsilon(0.001));
    blend.undo(scene);
    CHECK(scene.get<Camera>(e).zoom == 2.0f);
    CHECK(scene.get<Camera>(e).rotation == 10.0f);
}
