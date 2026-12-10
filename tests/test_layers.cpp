// Layers and parallax (Milestone 41, docs/layers.md): Layer items in the
// Layers service name a layer number and give it settings; each camera draws
// a layer through its own view (parallax, zoom rate, drifting, repeated
// copies), tinted, sorted by height, or hidden.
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
#include "px/scene/Components.hpp"
#include "px/scene/Layers.hpp"
#include "px/scene/Scene.hpp"
#include "px/scene/Services.hpp"
#include "px/scripting/ScriptLibrary.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;

namespace {

// Keeps what is drawn.
class Recording final : public render::IRenderer2D {
public:
    std::vector<render::SpriteDraw> sprites;
    struct LightDraw {
        Vec2 centre;
        float radius;
    };
    std::vector<LightDraw> lights;
    render::TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override { return ++m_next; }
    void destroyTexture(render::TextureHandle) override {}
    Vec2i textureSize(render::TextureHandle) const override { return {16, 16}; }
    void beginFrame(Color) override {}
    void drawSprite(const render::SpriteDraw& draw) override { sprites.push_back(draw); }
    void fillRect(const Rect&, Color) override {}
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}
    bool beginLights(Vec2, Color, float) override { return true; }
    void drawLight(Vec2 centre, float radius, Color) override { lights.push_back({centre, radius}); }
    [[nodiscard]] bool canLight() const override { return true; }

private:
    render::TextureHandle m_next = 0;
};

// A scene with its services and a Layer item for `number` in Layers.
Entity addLayer(Scene& scene, const char* name, Layer layer) {
    ensureServices(scene);
    const Entity e = scene.createEntity(name, findService(scene, ServiceKind::Layers));
    scene.set(e, layer);
    return e;
}

Entity addSprite(Scene& scene, const char* name, Vec2 at, int layer, Vec2 size = {16.0f, 16.0f}) {
    const Entity e = scene.createEntity(name);
    scene.set(e, Transform{at});
    Sprite sprite;
    sprite.size = size;
    sprite.layer = layer;
    scene.set(e, sprite);
    return e;
}

render::Camera2D cameraAt(Vec2 center, float zoom = 1.0f) {
    render::Camera2D camera;
    camera.center = center;
    camera.zoom = zoom;
    camera.viewport = {320.0f, 180.0f};
    return camera;
}

struct Drawing {
    Recording r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache textures{r, files, registry};
    render::SceneRenderStats draw(const Scene& scene, const render::Camera2D& camera,
                                  const render::SceneRenderOptions& options = {}) {
        r.sprites.clear();
        r.lights.clear();
        return render::renderScene(scene, camera, r, textures, options);
    }
};

} // namespace

TEST_CASE("Layers: kept in the Layers service, by number; the first with a number counts") {
    Scene scene;
    Layer far;
    far.number = -20;
    far.parallax = {0.25f, 0.25f};
    const Entity hills = addLayer(scene, "Hills", far);
    Layer sky;
    sky.number = -30;
    addLayer(scene, "Sky", sky);
    Layer again;
    again.number = -20;
    again.parallax = {0.9f, 0.9f};
    addLayer(scene, "Hills again", again);

    const auto looks = layerLooks(scene);
    REQUIRE(looks.size() == 2);
    CHECK(looks[0].layer.number == -30);
    CHECK(looks[1].layer.number == -20);
    CHECK(looks[1].entity == hills); // the first in the tree with -20
    REQUIRE(findLayer(looks, -20) != nullptr);
    CHECK(findLayer(looks, -20)->layer.parallax == Vec2{0.25f, 0.25f});
    CHECK(findLayer(looks, 0) == nullptr);

    // Only layers go in Layers, and layers go nowhere else.
    std::string why;
    const Entity stray = scene.createEntity("Stray");
    scene.set(stray, Transform{});
    CHECK_FALSE(canHold(scene, ServiceKind::Layers, stray, &why));
    CHECK(why.find("layer") != std::string::npos);
    const Entity loose = scene.createEntity("Loose");
    scene.set(loose, Layer{});
    CHECK_FALSE(canHold(scene, ServiceKind::World, loose, &why));
    CHECK(why.find("Layers") != std::string::npos);
    const auto problems = placeProblems(scene);
    CHECK(std::any_of(problems.begin(), problems.end(),
                      [](const PlaceProblem& p) { return p.message.find("Loose") != std::string::npos; }));
    scene.destroyEntity(loose);

    // What draws on which layer.
    const Entity s = addSprite(scene, "Thing", {}, 7);
    CHECK(drawLayerOf(scene, s) == 7);
    const Entity label = scene.createEntity("Label");
    Text text;
    text.layer = 3;
    scene.set(label, text);
    CHECK(drawLayerOf(scene, label) == 3);
    text.screen = true;
    scene.set(label, text);
    CHECK_FALSE(drawLayerOf(scene, label).has_value()); // the screen's layers only order it there
    CHECK_FALSE(drawLayerOf(scene, stray).has_value());
}

TEST_CASE("Layers: saved with only what changed; checked when loaded") {
    Scene scene;
    Layer plain;
    plain.number = 5;
    addLayer(scene, "Plain", plain);
    const std::string written = project::serializeScene(scene);
    const auto from = written.find("\"Layer\"");
    REQUIRE(from != std::string::npos);
    const std::string part = written.substr(from, written.find('}', from) - from);
    CHECK(part.find("\"number\"") != std::string::npos);
    for (const char* field : {"parallax", "anchor", "zoomRate", "scroll", "repeat", "visible", "tint", "sortByY"}) {
        CHECK_MESSAGE(part.find(std::string("\"") + field + "\"") == std::string::npos, field);
    }

    Scene changed;
    Layer all;
    all.number = -10;
    all.parallax = {0.5f, 0.25f};
    all.anchor = {100.0f, 50.0f};
    all.zoomRate = 0.5f;
    all.scroll = {-12.0f, 0.0f};
    all.repeat = {640.0f, 0.0f};
    all.visible = false;
    all.tint = {200, 180, 255, 255};
    all.sortByY = true;
    const Entity e = addLayer(changed, "Clouds", all);
    const std::string text = project::serializeScene(changed);
    auto loaded = project::parseScene(text, "layers.scene.json");
    REQUIRE_MESSAGE(loaded.ok(), (loaded.ok() ? "" : loaded.error().message));
    const Layer& back = loaded->get<Layer>(loaded->findById(changed.get<EntityInfo>(e).id));
    CHECK(back.number == -10);
    CHECK(back.parallax == all.parallax);
    CHECK(back.anchor == all.anchor);
    CHECK(back.zoomRate == 0.5f);
    CHECK(back.scroll == all.scroll);
    CHECK(back.repeat == all.repeat);
    CHECK_FALSE(back.visible);
    CHECK(back.tint == all.tint);
    CHECK(back.sortByY);
    CHECK(project::serializeScene(loaded.value()) == text);

    // A negative repeat is refused, and so is a layer outside Layers.
    std::string bad = text;
    const auto at = bad.find("[", bad.find("\"repeat\""));
    bad.replace(at, bad.find("]", at) - at + 1, "[-5, 0]");
    auto refused = project::parseScene(bad, "layers.scene.json");
    REQUIRE_FALSE(refused);
    CHECK(refused.error().message.find("repeat") != std::string::npos);
}

TEST_CASE("Layers: a layer's view moves by its parallax from its anchor, drifts and zooms by its rate") {
    Layer layer;
    // Parallax 1 (the default) is the camera itself, exactly, whatever the anchor.
    layer.anchor = {33.3f, -7.1f};
    const Vec2 camera{1234.567f, -89.01f};
    LayerView v = layerView(layer, camera, 2.0f, 10.0);
    CHECK(v.center == camera);
    CHECK(v.zoom == 2.0f);

    // Half: the layer moves half as far from its anchor.
    layer.parallax = {0.5f, 0.0f};
    layer.anchor = {100.0f, 40.0f};
    v = layerView(layer, {300.0f, 500.0f}, 1.0f, 0.0);
    CHECK(v.center == Vec2{200.0f, 40.0f}); // at the anchor the layer is where it was placed
    CHECK(layerView(layer, {100.0f, 40.0f}, 1.0f, 0.0).center == Vec2{100.0f, 40.0f});

    // Drifting 10 units a second to the left: after 3 seconds things are 30 further left.
    layer.parallax = {1.0f, 1.0f};
    layer.scroll = {-10.0f, 0.0f};
    v = layerView(layer, {0.0f, 0.0f}, 1.0f, 3.0);
    CHECK(v.center == Vec2{30.0f, 0.0f});

    // Zoom rate 0: the camera's zoom leaves the layer alone; 0.5 takes its square root.
    layer.scroll = {};
    layer.zoomRate = 0.0f;
    CHECK(layerView(layer, {}, 4.0f, 0.0).zoom == 1.0f);
    layer.zoomRate = 0.5f;
    CHECK(layerView(layer, {}, 4.0f, 0.0).zoom == doctest::Approx(2.0f));

    // A point of the camera's view in the layer's world, and back (Studio picks things this way).
    layer.parallax = {0.25f, 0.5f};
    const LayerView far = layerView(layer, {400.0f, 100.0f}, 4.0f, 0.0);
    const Vec2 point{420.0f, 90.0f};
    const Vec2 inLayer = toLayer(far, {400.0f, 100.0f}, 4.0f, point);
    CHECK(inLayer.x == doctest::Approx(far.center.x + 20.0f * 2.0f));
    const Vec2 back = fromLayer(far, {400.0f, 100.0f}, 4.0f, inLayer);
    CHECK(back.x == doctest::Approx(point.x));
    CHECK(back.y == doctest::Approx(point.y));
}

TEST_CASE("Layers: a repeating layer's copies cover the view, at most the limit") {
    Layer layer;
    CHECK(layerCopies(layer, {-160.0f, -90.0f, 320.0f, 180.0f}) == std::vector<Vec2>{Vec2{}});
    layer.repeat = {100.0f, 0.0f};
    const auto copies = layerCopies(layer, {-160.0f, -90.0f, 320.0f, 180.0f});
    // Bands -2..1 meet the view, one more each side: -3..2.
    REQUIRE(copies.size() == 6);
    CHECK(copies.front() == Vec2{-300.0f, 0.0f});
    CHECK(copies.back() == Vec2{200.0f, 0.0f});
    CHECK(std::find(copies.begin(), copies.end(), Vec2{}) != copies.end());
    // Both ways, and a tiny repeat keeps the nearest copies.
    layer.repeat = {1.0f, 1.0f};
    const auto many = layerCopies(layer, {0.0f, 0.0f, 320.0f, 180.0f}, 50);
    CHECK(many.size() == 50);
    for (const Vec2 c : many)
        CHECK(std::abs(c.x - 160.0f) + std::abs(c.y - 90.0f) < 20.0f);
}

TEST_CASE("Layers: drawn through their own view: parallax, zoom rate, copies, tint, hidden") {
    Scene scene;
    Layer back;
    back.number = -10;
    back.parallax = {0.5f, 0.5f};
    const Entity backItem = addLayer(scene, "Back", back);
    addSprite(scene, "Far", {100.0f, 0.0f}, -10);
    addSprite(scene, "Near", {100.0f, 0.0f}, 0);
    Drawing d;
    const auto camera = cameraAt({100.0f, 0.0f});

    // Near is in the middle (160 - 8); Far moved half as far: the view's middle is at 50.
    auto stats = d.draw(scene, camera);
    REQUIRE(d.r.sprites.size() == 2);
    CHECK(d.r.sprites[0].dest.x == 202.0f);
    CHECK(d.r.sprites[1].dest.x == 152.0f);
    CHECK(stats.sprites == 2);

    // Without layer views (Studio's editing view), where it is placed.
    render::SceneRenderOptions placed;
    placed.layerViews = false;
    d.draw(scene, camera, placed);
    CHECK(d.r.sprites[0].dest.x == 152.0f);

    // Tinted.
    scene.get<Layer>(backItem).tint = {128, 64, 255, 255};
    d.draw(scene, camera);
    CHECK(d.r.sprites[0].tint == Color{128, 64, 255, 255});
    CHECK(d.r.sprites[1].tint == colors::white);

    // Hidden, by the layer or by the editor.
    scene.get<Layer>(backItem).visible = false;
    CHECK(d.draw(scene, camera).sprites == 1);
    scene.get<Layer>(backItem).visible = true;
    render::SceneRenderOptions hide;
    hide.hiddenLayers = {0};
    d.draw(scene, camera, hide);
    REQUIRE(d.r.sprites.size() == 1);
    CHECK(d.r.sprites[0].dest.x == 202.0f);

    // Zoom rate 0: a camera at 2x shows the layer at 1x.
    scene.get<Layer>(backItem).zoomRate = 0.0f;
    d.draw(scene, cameraAt({100.0f, 0.0f}, 2.0f));
    REQUIRE(d.r.sprites.size() == 2);
    CHECK(d.r.sprites[0].dest.w == 16.0f);
    CHECK(d.r.sprites[1].dest.w == 32.0f);

    // Repeating every 100 units: copies at -90, 10 and 110 cover the 320-wide view around 0.
    Scene strip;
    Layer repeat;
    repeat.number = 1;
    repeat.repeat = {100.0f, 0.0f};
    addLayer(strip, "Strip", repeat);
    addSprite(strip, "Post", {10.0f, 0.0f}, 1);
    stats = d.draw(strip, cameraAt({0.0f, 0.0f}));
    std::vector<float> xs;
    for (const auto& s : d.r.sprites)
        xs.push_back(s.dest.x + 8.0f - 160.0f);
    std::sort(xs.begin(), xs.end());
    CHECK(xs == std::vector<float>{-90.0f, 10.0f, 110.0f});

    // Drifting with the game's time (options.time), not in Studio's editing view.
    strip.get<Layer>(strip.findByName("Strip")).repeat = {};
    strip.get<Layer>(strip.findByName("Strip")).scroll = {-10.0f, 0.0f};
    render::SceneRenderOptions later;
    later.time = 2.0;
    d.draw(strip, cameraAt({0.0f, 0.0f}), later);
    REQUIRE(d.r.sprites.size() == 1);
    CHECK(d.r.sprites[0].dest.x == 160.0f + 10.0f - 20.0f - 8.0f);
    later.layerDrift = false;
    d.draw(strip, cameraAt({0.0f, 0.0f}), later);
    CHECK(d.r.sprites[0].dest.x == 160.0f + 10.0f - 8.0f);
}

TEST_CASE("Layers: sorted by height, tilemap rows between the things standing on them") {
    Scene scene;
    Layer ground;
    ground.number = 0;
    ground.sortByY = true;
    const Entity item = addLayer(scene, "Ground", ground);
    const Entity mapEntity = scene.createEntity("Map");
    scene.set(mapEntity, Transform{{-8.0f, -24.0f}});
    Tilemap map;
    map.width = 1;
    map.height = 3;
    map.tileSize = {16.0f, 16.0f};
    map.tiles = {0, 0, 0};
    scene.set(mapEntity, map);
    // Rows end at -8, 8 and 24. Low first in the tree, high second.
    addSprite(scene, "Low", {0.0f, 20.0f}, 0, {4.0f, 4.0f});
    addSprite(scene, "High", {0.0f, -20.0f}, 0, {4.0f, 4.0f});
    addSprite(scene, "OnTheEdge", {0.0f, 8.0f}, 0, {2.0f, 2.0f});
    Drawing d;
    d.draw(scene, cameraAt({}));
    const auto order = [&] {
        std::string out;
        for (const auto& s : d.r.sprites) {
            if (s.dest.w == 16.0f)
                out += "T";
            else if (s.dest.w == 4.0f)
                out += s.dest.y < 90.0f ? "h" : "l";
            else
                out += "e";
        }
        return out;
    };
    // High (-20), row 0 (-8), row 1 (8) then the sprite on its edge, Low (20), row 2 (24).
    CHECK(order() == "hTTelT");
    scene.get<Layer>(item).sortByY = false;
    d.draw(scene, cameraAt({}));
    CHECK(order() == "TTTlhe"); // tilemaps first, then the tree's order
}

TEST_CASE("Layers: lights move with their layer; a hidden layer's lights are off") {
    Scene scene;
    ensureServices(scene);
    Lighting dark;
    scene.set(findService(scene, ServiceKind::Atmosphere), dark);
    Layer back;
    back.number = -5;
    back.parallax = {0.0f, 0.0f};
    const Entity item = addLayer(scene, "Back", back);
    const Entity lamp = addSprite(scene, "Lamp", {50.0f, 0.0f}, -5);
    scene.set(lamp, Light{});
    const Entity torch = addSprite(scene, "Torch", {50.0f, 0.0f}, 0);
    scene.set(torch, Light{});
    Drawing d;
    // The camera has moved 50 right: the plain light is in the middle, the far one stayed put.
    const auto stats = d.draw(scene, cameraAt({50.0f, 0.0f}));
    CHECK(stats.lit);
    REQUIRE(d.r.lights.size() == 2);
    CHECK(d.r.lights[0].centre.x == 160.0f + 50.0f);
    CHECK(d.r.lights[1].centre.x == 160.0f);
    scene.get<Layer>(item).visible = false;
    d.draw(scene, cameraAt({50.0f, 0.0f}));
    CHECK(d.r.lights.size() == 1);
}

TEST_CASE("Layers: a turned camera turns every layer; several cameras each show the layer by their view") {
    Scene scene;
    Layer back;
    back.number = -1;
    back.parallax = {0.5f, 0.5f};
    addLayer(scene, "Back", back);
    addSprite(scene, "Far", {0.0f, 0.0f}, -1);
    Drawing d;
    auto camera = cameraAt({40.0f, 0.0f});
    camera.rotation = 30.0f;
    d.draw(scene, camera);
    REQUIRE(d.r.sprites.size() == 1);
    CHECK(d.r.sprites[0].rotation == -30.0f);

    std::vector<render::Camera2D> cameras{cameraAt({40.0f, 0.0f}), cameraAt({-40.0f, 0.0f})};
    cameras[1].offset = {0.0f, 0.0f};
    d.r.sprites.clear();
    render::renderScene(scene, cameras, {320.0f, 180.0f}, d.r, d.textures);
    REQUIRE(d.r.sprites.size() == 2);
    CHECK(d.r.sprites[0].dest.x == 160.0f - 20.0f - 8.0f);
    CHECK(d.r.sprites[1].dest.x == 160.0f + 20.0f - 8.0f);
}

TEST_CASE("Layers over the network: their settings replicate (protocol 13); drifting is each device's own") {
    CHECK(net::kProtocolVersion >= 13);
    Scene server;
    Layer layer;
    layer.number = -10;
    const Entity e = addLayer(server, "Clouds", layer);
    Scene client = server;
    net::NetIdMap ids;
    ids.assignInitial(server);
    const net::WorldState before = net::captureWorld(server, ids, 1);
    Layer& changed = server.get<Layer>(e);
    changed.parallax = {0.5f, 0.25f};
    changed.scroll = {-20.0f, 0.0f};
    changed.repeat = {640.0f, 0.0f};
    changed.visible = false;
    changed.tint = {10, 20, 30, 255};
    changed.sortByY = true;
    const net::WorldState after = net::captureWorld(server, ids, 2);
    net::ByteWriter w;
    net::writeWorldDelta(w, before, after);
    net::ByteReader r(w.data());
    auto state = net::readWorldDelta(r, before);
    REQUIRE(state);
    net::SceneReplica replica(client);
    replica.apply(state.value());
    const Layer& got = client.get<Layer>(client.findById(server.get<EntityInfo>(e).id));
    CHECK(got.parallax == changed.parallax);
    CHECK(got.scroll == changed.scroll);
    CHECK(got.repeat == changed.repeat);
    CHECK_FALSE(got.visible);
    CHECK(got.tint == changed.tint);
    CHECK(got.sortByY);
}

TEST_CASE("Layers: server scripts find layers by name or number and change them") {
    Scene scene;
    Layer sky;
    sky.number = -30;
    addLayer(scene, "Sky", sky);
    Layer hills;
    hills.number = -20;
    addLayer(scene, "Hills", hills);
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId script{Guid(0x1A7, 1)};
    REQUIRE(library
                ->add(script, "scripts/rules.luau", R"(
local Rules = {}
function Rules:Start()
    local all = Layers.getAll()
    Layers.get(-20):set("Layer", "parallax", Vec2(0.3, 0.3))
    Layers.get("Sky"):set("Layer", "visible", false)
    Layers.get("Hills"):set("Layer", "scroll", Vec2(-120, 0))
    Tween.to(Layers.get("Hills"), {["Layer.tint"] = "#ff9a5c"}, 0.1)
    print(#all, all[1].name, all[2].name)
    print(pcall(function() Layers.get("Sky"):removeComponent("Layer") end))
end
return Rules
)")
                .ok());
    const Entity rules = scene.createEntity("Rules");
    scene.set(rules, Scripts{{AttachedScript{script, {}}}});
    project::ProjectManifest m;
    m.name = "Layers";
    auto session = runtime::GameSession::create(m, std::move(scene), library);
    REQUIRE(session.ok());
    auto& s = *session.value();
    for (int i = 0; i < 20; ++i)
        s.tick(); // the tween (0.1 s) ends
    CHECK(s.state().scriptErrors == 0);
    const Scene& w = s.scene();
    CHECK(w.get<Layer>(w.findByName("Hills")).parallax == Vec2{0.3f, 0.3f});
    CHECK(w.get<Layer>(w.findByName("Hills")).scroll == Vec2{-120.0f, 0.0f});
    CHECK(w.get<Layer>(w.findByName("Hills")).tint == Color{0xff, 0x9a, 0x5c, 0xff}); // docs/layers.md's example
    CHECK_FALSE(w.get<Layer>(w.findByName("Sky")).visible);
    CHECK(w.tryGet<Layer>(w.findByName("Sky")) != nullptr); // scripts cannot take a layer apart
}
