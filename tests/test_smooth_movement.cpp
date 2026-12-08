// Smooth movement (Milestone 39, docs/smooth-movement.md): positions between
// pixels, turning and scaling between ticks, the movement setting, pixel-art
// sprites kept sharp between screen pixels, and the own character drawn
// between its predicted ticks online.
#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/core/Math.hpp"
#include "px/net/GameClient.hpp"
#include "px/net/GameServer.hpp"
#include "px/net/Loopback.hpp"
#include "px/project/Project.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/FrameRecorder.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/TextureCache.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/runtime/TickBlend.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;

namespace {

// Keeps what is drawn.
class Recording final : public render::IRenderer2D {
public:
    std::vector<render::SpriteDraw> sprites;
    render::TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override { return ++m_next; }
    void destroyTexture(render::TextureHandle) override {}
    Vec2i textureSize(render::TextureHandle) const override { return {16, 16}; }
    void beginFrame(Color) override {}
    void drawSprite(const render::SpriteDraw& draw) override { sprites.push_back(draw); }
    void fillRect(const Rect&, Color) override {}
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}

private:
    render::TextureHandle m_next = 0;
};

std::string projectJson(std::string_view display) {
    return std::string(R"({"format": "px.project", "formatVersion": 2, "name": "Moves",
  "id": "dddddddd-0000-4000-8000-000000000001", "startScene": "dddddddd-0000-4000-8000-000000000002",
  "settings": {"display": {"virtualResolution": [320, 180])") +
           std::string(display) + R"(}},
  "assets": [{"id": "dddddddd-0000-4000-8000-000000000002", "type": "scene", "path": "scenes/main.scene.json"}]})";
}

} // namespace

TEST_CASE("Smooth movement: turning blends the short way round") {
    CHECK(lerpAngle(0.0f, 90.0f, 0.5f) == doctest::Approx(45.0f));
    CHECK(lerpAngle(350.0f, 10.0f, 0.5f) == doctest::Approx(360.0f)); // through 0, not 180
    CHECK(lerpAngle(10.0f, 350.0f, 0.5f) == doctest::Approx(0.0f));
    CHECK(lerpAngle(-170.0f, 170.0f, 0.5f) == doctest::Approx(-180.0f));
    CHECK(lerpAngle(0.0f, 720.0f + 30.0f, 0.5f) == doctest::Approx(15.0f)); // whole turns do not count
    CHECK(lerpAngle(20.0f, 80.0f, 0.0f) == 20.0f);
    CHECK(lerpAngle(20.0f, 80.0f, 1.0f) == 80.0f); // the end exactly, whatever the wrapping
    CHECK(lerpAngle(20.0f, 800.0f, 1.0f) == 800.0f);
}

TEST_CASE("Smooth movement: two transforms blended part of the way") {
    Transform from{{0.0f, 10.0f}, 350.0f, {1.0f, 1.0f}};
    Transform to{{8.0f, 14.0f}, 10.0f, {3.0f, -1.0f}};
    const auto quarter = blendTransforms(from, to, 0.25f, 64.0f);
    REQUIRE(quarter);
    CHECK(quarter->position.x == doctest::Approx(2.0f));
    CHECK(quarter->position.y == doctest::Approx(11.0f));
    CHECK(quarter->rotation == doctest::Approx(355.0f));
    CHECK(quarter->scale.x == doctest::Approx(1.5f));
    CHECK(quarter->scale.y == 1.0f); // a flip switches halfway, it is not squashed through nothing
    const auto most = blendTransforms(from, to, 0.75f, 64.0f);
    REQUIRE(most);
    CHECK(most->scale.y == -1.0f);
    // The ends are the transforms themselves.
    CHECK(blendTransforms(from, to, 0.0f, 64.0f)->rotation == 350.0f);
    CHECK(blendTransforms(from, to, 1.0f, 64.0f)->rotation == 10.0f);
    // A jump (a respawn, a door) is not slid.
    to.position = {100.0f, 10.0f};
    CHECK_FALSE(blendTransforms(from, to, 0.5f, 64.0f));
}

TEST_CASE("Smooth movement: pictures between ticks, and everything put back after") {
    Scene scene;
    const Entity mover = scene.createEntity("mover");
    scene.set(mover, Transform{{10.0f, 20.0f}, 0.0f, {1.0f, 1.0f}});
    const Entity jumper = scene.createEntity("jumper");
    scene.set(jumper, Transform{{0.0f, 0.0f}});
    const Entity still = scene.createEntity("still");
    scene.set(still, Transform{{5.0f, 5.0f}});
    const Entity cam = scene.createEntity("camera");
    scene.set(cam, Transform{});
    Camera camera;
    camera.position = {100.0f, 50.0f};
    scene.set(cam, camera);

    runtime::TickBlend blend;
    blend.remember(scene);
    // A tick: things move, turn, grow; one teleports; one is made.
    scene.get<Transform>(mover) = Transform{{14.0f, 20.0f}, 90.0f, {2.0f, 2.0f}};
    scene.get<Transform>(jumper).position = {300.0f, 0.0f};
    scene.get<Camera>(cam).position = {104.0f, 50.0f};
    const Entity fresh = scene.createEntity("fresh");
    scene.set(fresh, Transform{{40.0f, 40.0f}});

    blend.apply(scene, 0.25f);
    CHECK(blend.applied());
    CHECK(scene.get<Transform>(mover).position.x == doctest::Approx(11.0f));
    CHECK(scene.get<Transform>(mover).rotation == doctest::Approx(22.5f));
    CHECK(scene.get<Transform>(mover).scale.x == doctest::Approx(1.25f));
    CHECK(scene.get<Transform>(jumper).position.x == 300.0f); // where it is now
    CHECK(scene.get<Transform>(fresh).position.x == 40.0f);
    CHECK(scene.get<Transform>(still).position.x == 5.0f);
    CHECK(scene.get<Camera>(cam).position.x == doctest::Approx(101.0f));
    // A second picture before the next tick: further along, from the game's places.
    blend.apply(scene, 0.5f);
    CHECK(scene.get<Transform>(mover).position.x == doctest::Approx(12.0f));
    blend.undo(scene);
    CHECK_FALSE(blend.applied());
    CHECK(scene.get<Transform>(mover).position.x == 14.0f); // exactly as the game has it
    CHECK(scene.get<Transform>(mover).rotation == 90.0f);
    CHECK(scene.get<Camera>(cam).position.x == 104.0f);

    {
        const runtime::TickBlend::Scope scope(blend, scene, 0.5f);
        CHECK(scene.get<Transform>(mover).position.x == doctest::Approx(12.0f));
    }
    CHECK(scene.get<Transform>(mover).position.x == 14.0f);

    // At the tick itself, in another scene, or once forgotten: as it is.
    blend.apply(scene, 1.0f);
    CHECK(scene.get<Transform>(mover).position.x == 14.0f);
    blend.undo(scene);
    Scene other = scene;
    blend.apply(other, 0.5f);
    CHECK(other.get<Transform>(mover).position.x == 14.0f);
    blend.undo(other);
    blend.forget();
    blend.apply(scene, 0.5f);
    CHECK(scene.get<Transform>(mover).position.x == 14.0f);
    blend.undo(scene);
}

TEST_CASE("Smooth movement: the project setting, written only when it differs from the look") {
    auto plain = project::parseProjectManifest(projectJson(""), "project.json");
    REQUIRE(plain);
    CHECK_FALSE(plain->settings.display.movement);
    CHECK(plain->settings.display.movementOrLook() == project::Movement::Pixel);
    CHECK(project::serializeProjectManifest(plain.value()).find("\"movement\"") == std::string::npos);

    // The smooth look moves smoothly unless told otherwise.
    auto look = project::parseProjectManifest(projectJson(R"(, "look": "smooth")"), "project.json");
    REQUIRE(look);
    CHECK(look->settings.display.movementOrLook() == project::Movement::Smooth);
    auto still =
        project::parseProjectManifest(projectJson(R"(, "look": "smooth", "movement": "pixel")"), "project.json");
    REQUIRE(still);
    CHECK(still->settings.display.movementOrLook() == project::Movement::Pixel);

    auto smooth = project::parseProjectManifest(projectJson(R"(, "movement": "smooth")"), "project.json");
    REQUIRE(smooth);
    CHECK(smooth->settings.display.movement == project::Movement::Smooth);
    CHECK(smooth->settings.display.movementOrLook() == project::Movement::Smooth);
    auto again = project::parseProjectManifest(project::serializeProjectManifest(smooth.value()), "project.json");
    REQUIRE(again);
    CHECK(again->settings.display.movement == project::Movement::Smooth);

    auto bad = project::parseProjectManifest(projectJson(R"(, "movement": "wobbly")"), "project.json");
    REQUIRE_FALSE(bad);
    CHECK(bad.error().message.find("movement") != std::string::npos);
    CHECK(bad.error().message.find("wobbly") != std::string::npos);
    CHECK(project::parseMovement("pixel") == project::Movement::Pixel);
    CHECK_FALSE(project::parseMovement("Smooth"));
    CHECK(project::movementName(project::Movement::Smooth) == "smooth");
}

TEST_CASE("Smooth movement: pixel-art sprites are drawn with sharp squares between screen pixels") {
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    Recording renderer;
    render::TextureCache cache(renderer, files, registry);
    Scene scene;
    const Entity e = scene.createEntity("ship");
    scene.set(e, Transform{{100.0f, 50.0f}, 30.0f});
    Sprite sprite;
    sprite.size = {10, 10};
    scene.set(e, sprite);
    render::Camera2D camera;
    camera.center = {100, 50};
    camera.viewport = {200, 100};
    (void)render::renderScene(scene, camera, renderer, cache);
    REQUIRE(renderer.sprites.size() == 1);
    CHECK_FALSE(renderer.sprites[0].smoothPixels); // pixel movement: as always
    renderer.sprites.clear();
    camera.smoothPixelArt = true;
    camera.snap = 3.0f;
    (void)render::renderScene(scene, camera, renderer, cache);
    REQUIRE(renderer.sprites.size() == 1);
    CHECK(renderer.sprites[0].smoothPixels);

    // The frame recorder keeps the difference (a frame drawn the other way is a new frame).
    Recording screen;
    render::FrameRecorder recorder(screen);
    render::SpriteDraw draw = renderer.sprites[0];
    recorder.beginFrame(colors::black);
    recorder.drawSprite(draw);
    recorder.replay();
    REQUIRE(screen.sprites.size() == 1);
    CHECK(screen.sprites[0].smoothPixels);
    recorder.beginFrame(colors::black);
    draw.smoothPixels = false;
    recorder.drawSprite(draw);
    CHECK_FALSE(recorder.sameAsShown());
}

TEST_CASE("Smooth movement online: the own character is drawn between its predicted ticks") {
    DirectoryFileSystem gameFiles(std::string(PX_EXAMPLES_DIR) + "/platformer");
    auto game = runtime::loadGame(gameFiles);
    REQUIRE(game);
    net::LoopbackNetwork network(3);
    auto endpoint = network.listen(7400);
    REQUIRE(endpoint);
    auto server = net::GameServer::create(game.value(), std::move(endpoint.value()), {});
    REQUIRE(server);
    net::ClientOptions options;
    options.playerName = "Ada";
    auto client = net::GameClient::create(game.value(), network.connect(7400), options);
    REQUIRE(client);
    net::GameClient& c = *client.value();
    double time = 0.0;
    std::uint32_t held = 0;
    const auto step = [&] {
        time += 1.0 / (*server)->tickRate();
        network.setTime(time);
        (*server)->tick();
        c.receive(time);
        c.tick(runtime::InputFrame{held, 0});
        c.updateView(time);
    };
    for (int i = 0; i < 600 && c.status() != net::GameClient::Status::Playing; ++i)
        step();
    REQUIRE(c.status() == net::GameClient::Status::Playing);
    for (int i = 0; i < 60; ++i)
        step(); // landed and settled
    held = 1u << (*server)->session().actions().find("move_right");
    for (int i = 0; i < 30; ++i)
        step(); // running
    const Entity own = c.character();
    REQUIRE_FALSE(own.isNull());
    // The same moment drawn at the tick, halfway to it and at the tick before.
    c.updateView(time, 1.0f);
    const Vec2 now = c.view().worldPosition(own);
    c.updateView(time, 0.5f);
    const Vec2 half = c.view().worldPosition(own);
    c.updateView(time, 0.0f);
    const Vec2 before = c.view().worldPosition(own);
    CHECK(now.x > before.x); // it runs right
    CHECK(half.x == doctest::Approx((now.x + before.x) * 0.5f));
    CHECK(half.y == doctest::Approx((now.y + before.y) * 0.5f));
    CHECK(now.x - before.x < 8.0f); // one tick's run, not a jump
    // Pixel movement draws it where it is predicted (plus any smoothing of a correction).
    c.updateView(time);
    CHECK(c.view().worldPosition(own).x == now.x);
}
