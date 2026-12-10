// Lighting: normal maps and colour (Milestone 46, docs/lighting.md): normal
// maps guessed from pictures, their colours turned with a sprite, the
// shading program both renderers run, the order the renderers are asked to
// draw in, light detail, coloured shadows, and the new fields.
#include <doctest.h>

#include "px/assets/AssetRegistry.hpp"
#include "px/assets/Image.hpp"
#include "px/assets/NormalMaps.hpp"
#include "px/core/FileSystem.hpp"
#include "px/net/Bytes.hpp"
#include "px/net/Protocol.hpp"
#include "px/net/Replication.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/FrameRecorder.hpp"
#include "px/render/NormalLighting.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/Shadows.hpp"
#include "px/render/TextureCache.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"
#include "px/scene/Services.hpp"
#include "px/shading/Shader.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;

namespace {

const assets::AssetId kRock{Guid(46, 1)};
const assets::AssetId kRockNormals{Guid(46, 2)};

assets::Image filled(int w, int h, Color c) {
    assets::Image image;
    image.width = w;
    image.height = h;
    image.pixels.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
        image.pixels[i] = c.r;
        image.pixels[i + 1] = c.g;
        image.pixels[i + 2] = c.b;
        image.pixels[i + 3] = c.a;
    }
    return image;
}

const std::uint8_t* at(const assets::Image& image, int x, int y) {
    return &image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
                          static_cast<std::size_t>(x)) *
                         4u];
}

// Keeps the order of the lighting calls, and what is drawn meanwhile.
class Recording final : public render::IRenderer2D {
public:
    std::vector<std::string> calls;
    std::vector<float> details;
    std::vector<render::LightShade> shades;
    bool normals = true;

    render::TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override { return ++m_next; }
    void destroyTexture(render::TextureHandle) override {}
    Vec2i textureSize(render::TextureHandle) const override { return {16, 16}; }
    void beginFrame(Color) override {}
    void drawSprite(const render::SpriteDraw& d) override {
        calls.emplace_back(std::format("sprite {} {}", static_cast<int>(d.dest.x), static_cast<int>(d.tint.r)));
    }
    void fillRect(const Rect&, Color) override { calls.emplace_back("rect"); }
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}
    bool beginLights(Vec2, Color, float detail) override {
        calls.emplace_back("lights");
        details.push_back(detail);
        return true;
    }
    void drawLight(Vec2, float, Color) override { calls.emplace_back("light"); }
    void endLights() override { calls.emplace_back("end lights"); }
    [[nodiscard]] bool canLight() const override { return true; }
    [[nodiscard]] bool canKeepLights() const override { return true; }
    bool beginLightCells(Vec2) override {
        calls.emplace_back("cells");
        return true;
    }
    void endLightCells() override { calls.emplace_back("end cells"); }
    void addLightCell(const Rect&, Vec2) override { calls.emplace_back("add cell"); }
    void drawTriangles(render::TextureHandle, std::span<const render::GeometryVertex> corners,
                       render::BlendMode blend) override {
        calls.emplace_back(
            std::format("triangles {}{}", corners.size() / 3, blend == render::BlendMode::Multiply ? " multiply" : ""));
    }
    [[nodiscard]] bool canShadeNormals() const override { return normals; }
    bool beginNormals() override {
        calls.emplace_back("normals");
        return normals;
    }
    void endNormals() override { calls.emplace_back("end normals"); }
    void shadeLightCell(const Rect&, Vec2, const render::LightShade& shade) override {
        calls.emplace_back("shade");
        shades.push_back(shade);
    }

private:
    render::TextureHandle m_next = 0;
};

render::Camera2D camera() {
    render::Camera2D cam;
    cam.viewport = {320.0f, 180.0f};
    cam.center = {160.0f, 90.0f};
    return cam;
}

std::size_t indexOf(const std::vector<std::string>& calls, const std::string& what, std::size_t from = 0) {
    const auto it = std::find(calls.begin() + static_cast<std::ptrdiff_t>(from), calls.end(), what);
    return static_cast<std::size_t>(it - calls.begin());
}

bool has(const std::vector<std::string>& calls, const std::string& what) {
    return std::find(calls.begin(), calls.end(), what) != calls.end();
}

// A scene with a dark Lighting, a lamp, and a rock whose picture has a normal map.
struct LitRock {
    Scene scene;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    Entity lamp{};
    Entity rock{};

    LitRock() {
        ensureServices(scene);
        scene.set(findService(scene, ServiceKind::Atmosphere), Lighting{});
        lamp = scene.createEntity("Lamp");
        scene.set(lamp, Transform{{100.0f, 90.0f}});
        scene.set(lamp, Light{});
        rock = scene.createEntity("Rock");
        scene.set(rock, Transform{{130.0f, 90.0f}});
        Sprite s;
        s.texture = kRock;
        s.normalMap = kRockNormals;
        s.size = {16.0f, 16.0f};
        scene.set(rock, s);
        auto picture = assets::encodePng(filled(16, 16, Color{120, 120, 120, 255}));
        auto normals = assets::encodePng(assets::makeNormalMap(filled(16, 16, Color{120, 120, 120, 255})));
        REQUIRE(picture);
        REQUIRE(normals);
        files.addFile("rock.png", picture.value());
        files.addFile("rock_n.png", normals.value());
        REQUIRE(
            registry.add({kRock, assets::AssetType::Texture, "rock", "rock.png", assets::TextureFilter::Nearest}).ok());
        REQUIRE(registry
                    .add({kRockNormals, assets::AssetType::Texture, "rock normals", "rock_n.png",
                          assets::TextureFilter::Nearest})
                    .ok());
    }
};

} // namespace

TEST_CASE("Normal maps: a picture's guessed map rounds its edges off and stays flat in the middle") {
    assets::Image square = filled(24, 24, Color{0, 0, 0, 0});
    for (int y = 4; y < 20; ++y) {
        for (int x = 4; x < 20; ++x) {
            std::uint8_t* p = &square.pixels[(static_cast<std::size_t>(y) * 24u + static_cast<std::size_t>(x)) * 4u];
            p[0] = p[1] = p[2] = 128;
            p[3] = 255;
        }
    }
    assets::NormalMapSettings settings;
    settings.bumps = 0.0f;
    const assets::Image map = assets::makeNormalMap(square, settings);
    REQUIRE(map.width == 24);
    REQUIRE(map.height == 24);
    // The middle faces out of the screen.
    CHECK(std::abs(at(map, 12, 12)[0] - 128) <= 2);
    CHECK(std::abs(at(map, 12, 12)[1] - 128) <= 2);
    CHECK(at(map, 12, 12)[2] > 240);
    // Its edges face away from the middle: left is left, top is up (green up).
    CHECK(at(map, 4, 12)[0] < 100);
    CHECK(at(map, 19, 12)[0] > 156);
    CHECK(at(map, 12, 4)[1] > 156);
    CHECK(at(map, 12, 19)[1] < 100);
    // See-through stays see-through and flat.
    CHECK(at(map, 0, 0)[3] == 0);
    CHECK(at(map, 0, 0)[2] == 255);
    // The same picture and settings: the same map.
    CHECK(assets::makeNormalMap(square, settings).pixels == map.pixels);

    // Bumps: a light spot stands out of a flat picture.
    assets::Image spotted = filled(16, 16, Color{60, 60, 60, 255});
    for (int y = 6; y < 10; ++y) {
        for (int x = 6; x < 10; ++x) {
            std::uint8_t* p = &spotted.pixels[(static_cast<std::size_t>(y) * 16u + static_cast<std::size_t>(x)) * 4u];
            p[0] = p[1] = p[2] = 240;
        }
    }
    assets::NormalMapSettings bumps;
    bumps.bevel = 0.0f;
    bumps.bumps = 1.0f;
    const assets::Image bumpy = assets::makeNormalMap(spotted, bumps);
    CHECK(at(bumpy, 5, 8)[0] < 128); // the spot's left side faces left
    CHECK(at(bumpy, 10, 8)[0] > 128);
    bumps.invert = true;
    const assets::Image dented = assets::makeNormalMap(spotted, bumps);
    CHECK(at(dented, 5, 8)[0] > 128); // and right when dark parts stand out
}

TEST_CASE("Normal maps: colours give directions on the screen (y down)") {
    const auto flat = assets::normalOf(128, 128, 255);
    CHECK(flat[0] == doctest::Approx(0.0f).epsilon(0.01));
    CHECK(flat[1] == doctest::Approx(0.0f).epsilon(0.01));
    CHECK(flat[2] == doctest::Approx(1.0f).epsilon(0.01));
    const auto up = assets::normalOf(128, 255, 128);
    CHECK(up[1] < -0.9f);
    const auto right = assets::normalOf(255, 128, 128);
    CHECK(right[0] > 0.9f);
    // Always length 1.
    const auto any = assets::normalOf(10, 200, 90);
    CHECK(std::sqrt(any[0] * any[0] + any[1] * any[1] + any[2] * any[2]) == doctest::Approx(1.0f));
}

TEST_CASE("Normal maps: turned and mirrored sprites turn their normal colours too") {
    assets::Image right = filled(2, 1, Color{255, 128, 128, 255});
    // A quarter turn clockwise on the screen: right becomes down (green low).
    const assets::Image down = render::turnNormals(right, {}, 90, false, false);
    REQUIRE(down.width == 2);
    CHECK(at(down, 0, 0)[0] == 128);
    CHECK(at(down, 0, 0)[1] == 0);
    CHECK(at(down, 0, 0)[2] == 128);
    const assets::Image left = render::turnNormals(right, {}, 180, false, false);
    CHECK(at(left, 0, 0)[0] == 0);
    const assets::Image up = render::turnNormals(right, {}, 270, false, false);
    CHECK(at(up, 0, 0)[1] == 255);
    // Mirrored left to right: faces left.
    CHECK(at(render::turnNormals(right, {}, 0, true, false), 0, 0)[0] == 0);
    // Only a frame of a sheet.
    const assets::Image frame = render::turnNormals(right, Rect{1.0f, 0.0f, 1.0f, 1.0f}, 90, false, false);
    CHECK(frame.width == 1);
    CHECK(render::normalTurn(-90.0f) == 270);
    CHECK(render::normalTurn(359.6f) == 0);
    CHECK(render::normalTurn(std::nanf("")) == 0);
}

TEST_CASE("Normal maps: the shading program lights what faces the light, not what faces away") {
    const auto& program = render::normalShadeProgram();
    REQUIRE(program != nullptr);
    // Three pixels: facing left, out of the screen, right; and one without a normal map (black).
    std::vector<std::uint8_t> pixels{0, 128, 128, 255, 128, 128, 255, 255, 255, 128, 128, 255, 0, 0, 0, 255};
    const shading::Picture picture{pixels.data(), 4, 1};
    std::vector<std::uint8_t> out;
    // A low light far to the right: the right-facing pixel is lit, the left-facing one is not.
    render::LightShade shade;
    shade.at = {1000.0f, 0.5f};
    shade.height = 1.0f;
    shading::bake(*program, picture, render::shadeSettings(shade, {0, 0, 4, 1}), out);
    REQUIRE(out.size() == 16u);
    CHECK(out[0] == 0);
    CHECK(out[8] > 250);
    CHECK(out[4] < 10);
    CHECK(out[12] == 255); // no normal map: lit fully
    CHECK(out[3] == 255);
    // Right above: what faces out is lit fully.
    shade.at = {1.5f, 0.5f};
    shade.height = 1000.0f;
    shading::bake(*program, picture, render::shadeSettings(shade, {0, 0, 4, 1}), out);
    CHECK(out[4] > 250);
    // The sun from the left, low: the left-facing pixel is lit.
    const render::LightShade sun = render::sunShade({1.0f, 0.0f}, 10.0f);
    CHECK(sun.sun);
    CHECK(sun.towards[0] < -0.9f);
    shading::bake(*program, picture, render::shadeSettings(sun, {0, 0, 4, 1}), out);
    CHECK(out[0] > 240);
    CHECK(out[8] == 0);
    // Straight above.
    const render::LightShade noon = render::sunShade({1.0f, 0.0f}, 90.0f);
    CHECK(noon.towards[2] == doctest::Approx(1.0f));
}

TEST_CASE("Normal maps: the normal picture is drawn after the light map starts; lights are shaded in cells") {
    LitRock world;
    Recording r;
    render::TextureCache textures(r, world.files, world.registry);
    render::SceneRenderOptions options;
    options.lighting = true;
    render::SceneRenderStats stats = render::renderScene(world.scene, camera(), r, textures, options);
    const std::size_t lights = indexOf(r.calls, "lights");
    const std::size_t normals = indexOf(r.calls, "normals");
    REQUIRE(normals < r.calls.size());
    CHECK(lights < normals);
    const std::size_t end = indexOf(r.calls, "end normals", normals);
    REQUIRE(end < r.calls.size());
    // The rock in its normal colours (white tint) in the normal picture.
    CHECK(std::any_of(r.calls.begin() + static_cast<std::ptrdiff_t>(normals),
                      r.calls.begin() + static_cast<std::ptrdiff_t>(end),
                      [](const std::string& call) { return call.starts_with("sprite") && call.ends_with(" 255"); }));
    // The lamp: a cell, shaded, then added.
    const std::size_t cells = indexOf(r.calls, "cells", end);
    REQUIRE(cells < r.calls.size());
    const std::size_t shade = indexOf(r.calls, "shade", cells);
    CHECK(shade < indexOf(r.calls, "add cell", cells));
    CHECK(stats.normalLights == 1);
    REQUIRE(r.shades.size() == 1);
    CHECK_FALSE(r.shades[0].sun);
    CHECK(r.shades[0].height == doctest::Approx(32.0f));

    // Nothing with a normal map: no normal picture, the lamp drawn plainly.
    world.scene.get<Sprite>(world.rock).normalMap = {};
    r.calls.clear();
    stats = render::renderScene(world.scene, camera(), r, textures, options);
    CHECK_FALSE(has(r.calls, "normals"));
    CHECK_FALSE(has(r.calls, "cells"));
    CHECK(has(r.calls, "light"));
    CHECK(stats.normalLights == 0);

    // A renderer that cannot shade them: lights as before.
    world.scene.get<Sprite>(world.rock).normalMap = kRockNormals;
    r.normals = false;
    r.calls.clear();
    stats = render::renderScene(world.scene, camera(), r, textures, options);
    CHECK_FALSE(has(r.calls, "shade"));
    CHECK(stats.normalLights == 0);
}

TEST_CASE("Normal maps: other sprites are black in the normal picture; turned ones get turned colours") {
    LitRock world;
    const Entity plain = world.scene.createEntity("Plain");
    world.scene.set(plain, Transform{{40.0f, 40.0f}});
    Sprite s;
    s.texture = kRock;
    s.size = {16.0f, 16.0f};
    world.scene.set(plain, s);
    Recording r;
    render::TextureCache textures(r, world.files, world.registry);
    render::SceneRenderOptions options;
    options.lighting = true;
    (void)render::renderScene(world.scene, camera(), r, textures, options);
    const std::size_t normals = indexOf(r.calls, "normals");
    const std::size_t end = indexOf(r.calls, "end normals", normals);
    REQUIRE(end < r.calls.size());
    CHECK(std::any_of(r.calls.begin() + static_cast<std::ptrdiff_t>(normals),
                      r.calls.begin() + static_cast<std::ptrdiff_t>(end),
                      [](const std::string& call) { return call.starts_with("sprite") && call.ends_with(" 0"); }));
    CHECK(textures.normalPictureCount() == 0);

    // Turned by a quarter: its normal colours are turned once, then kept.
    world.scene.get<Transform>(world.rock).rotation = 90.0f;
    (void)render::renderScene(world.scene, camera(), r, textures, options);
    CHECK(textures.normalPictureCount() == 1);
    (void)render::renderScene(world.scene, camera(), r, textures, options);
    CHECK(textures.normalPictureCount() == 1);
    world.scene.get<Sprite>(world.rock).flipX = true;
    (void)render::renderScene(world.scene, camera(), r, textures, options);
    CHECK(textures.normalPictureCount() == 2);
}

TEST_CASE("Normal maps: light detail draws the light map finer, never finer than the screen") {
    LitRock world;
    world.scene.get<Sprite>(world.rock).normalMap = {};
    Recording r;
    render::TextureCache textures(r, world.files, world.registry);
    render::SceneRenderOptions options;
    options.lighting = true;
    Lighting& lighting = world.scene.get<Lighting>(findService(world.scene, ServiceKind::Atmosphere));
    lighting.detail = 4;
    render::SceneRenderStats stats = render::renderScene(world.scene, camera(), r, textures, options);
    CHECK(stats.lightDetail == 4);
    CHECK(r.details.back() == 4.0f);
    // A screen 2.5 pixels a game pixel: 3 at most.
    options.screenPixels = 2.5f;
    stats = render::renderScene(world.scene, camera(), r, textures, options);
    CHECK(stats.lightDetail == 3);
    // Exactly 2: 2.
    options.screenPixels = 2.0f;
    stats = render::renderScene(world.scene, camera(), r, textures, options);
    CHECK(stats.lightDetail == 2);
    // And never more than 4096 light pixels a side.
    options.screenPixels = 0.0f;
    render::Camera2D big = camera();
    big.viewport = {1600.0f, 900.0f};
    stats = render::renderScene(world.scene, big, r, textures, options);
    CHECK(stats.lightDetail == 2);
    lighting.detail = 1;
    stats = render::renderScene(world.scene, camera(), r, textures, options);
    CHECK(stats.lightDetail == 1);
}

TEST_CASE("Normal maps: the frame recorder passes the normal picture and shading on in order") {
    LitRock world;
    Lighting& lighting = world.scene.get<Lighting>(findService(world.scene, ServiceKind::Atmosphere));
    lighting.detail = 2;
    Recording direct;
    render::TextureCache directTextures(direct, world.files, world.registry);
    render::SceneRenderOptions options;
    options.lighting = true;
    (void)render::renderScene(world.scene, camera(), direct, directTextures, options);

    Recording target;
    render::FrameRecorder recorder(target);
    render::TextureCache textures(recorder, world.files, world.registry);
    recorder.beginFrame(colors::black);
    (void)render::renderScene(world.scene, camera(), recorder, textures, options);
    recorder.endFrame();
    recorder.replay();
    CHECK(target.calls == direct.calls);
    CHECK(target.details == direct.details);
    REQUIRE(target.shades.size() == direct.shades.size());
    for (std::size_t i = 0; i < target.shades.size(); ++i) {
        CHECK(target.shades[i].at.x == direct.shades[i].at.x);
        CHECK(target.shades[i].height == direct.shades[i].height);
    }
}

TEST_CASE("Normal maps: coloured shadows are multiplied in; black ones stay as they were") {
    const std::vector<render::Outline> outlines{{{100.0f, 40.0f}, {120.0f, 40.0f}, {120.0f, 60.0f}, {100.0f, 60.0f}}};
    render::ShadowShape shape;
    shape.outlines = &outlines;
    render::ShadowLight light;
    light.position = {50.0f, 50.0f};
    render::ShadowTriangles out;
    const Rect area{0.0f, 0.0f, 320.0f, 180.0f};
    render::castShadow(light, shape, area, out);
    CHECK_FALSE(out.solid.empty());
    CHECK(out.tintedSolid.empty());

    shape.color = Color{0, 0, 255, 255}; // blue glass
    out.clear();
    render::castShadow(light, shape, area, out);
    CHECK(out.solid.empty());
    REQUIRE_FALSE(out.tintedSolid.empty());
    CHECK_FALSE(out.empty());
    // Blue passes, red and green are stopped.
    const Color c = out.tintedSolid.front().color;
    CHECK(c.b == 255);
    CHECK(c.r == 0);
    // Half see-through: multiplied by half the colour (its alpha says how much).
    shape.opacity = 0.5f;
    out.clear();
    render::castShadow(light, shape, area, out);
    REQUIRE_FALSE(out.tintedSolid.empty());
    CHECK(std::abs(static_cast<int>(out.tintedSolid.front().color.a) - 128) <= 1);
    CHECK(std::abs(static_cast<int>(out.tintedSolid.front().color.b) - 128) <= 1);
    CHECK(out.tintedSolid.front().color.r == 0);
    // Soft edges with a big light, in the tinted list too.
    light.size = 20.0f;
    out.clear();
    render::castShadow(light, shape, area, out);
    CHECK_FALSE(out.tintedSoft.empty());
    CHECK(out.soft.empty());

    // In a scene: drawn multiplied into the light's cell.
    LitRock world;
    world.scene.get<Sprite>(world.rock).normalMap = {};
    ShadowCaster glass;
    glass.size = {10.0f, 10.0f};
    glass.color = Color{0, 0, 255, 255};
    world.scene.set(world.rock, glass);
    Recording r;
    render::TextureCache textures(r, world.files, world.registry);
    render::SceneRenderOptions options;
    options.lighting = true;
    (void)render::renderScene(world.scene, camera(), r, textures, options);
    CHECK(std::any_of(r.calls.begin(), r.calls.end(),
                      [](const std::string& call) { return call.ends_with("multiply"); }));
}

TEST_CASE("Normal maps: the new fields are saved only when changed, and checked when loaded") {
    Scene scene;
    ensureServices(scene);
    const Entity plain = scene.createEntity("Plain");
    scene.set(plain, Transform{});
    scene.set(plain, Light{});
    Sprite plainSprite;
    plainSprite.texture = kRock;
    scene.set(plain, plainSprite);
    scene.set(plain, ShadowCaster{});
    const std::string before = project::serializeScene(scene);
    CHECK(before.find("normalMap") == std::string::npos);
    CHECK(before.find("elevation") == std::string::npos);
    CHECK(before.find("\"color\": \"#000000ff\"") == std::string::npos);

    const Entity rock = scene.createEntity("Rock");
    scene.set(rock, Transform{});
    Sprite s;
    s.texture = kRock;
    s.normalMap = kRockNormals;
    scene.set(rock, s);
    Light l;
    l.height = 64.0f;
    l.elevation = 20.0f;
    scene.set(rock, l);
    ShadowCaster c;
    c.color = Color{255, 0, 0, 255};
    scene.set(rock, c);
    Lighting dark;
    dark.detail = 3;
    scene.set(findService(scene, ServiceKind::Atmosphere), dark);
    const std::string saved = project::serializeScene(scene);
    auto loaded = project::parseScene(saved, "normals.scene.json");
    REQUIRE_MESSAGE(loaded.ok(), (loaded.ok() ? "" : loaded.error().message));
    const Scene& back = loaded.value();
    const Entity backRock = back.findByName("Rock");
    CHECK(back.get<Sprite>(backRock).normalMap == kRockNormals);
    CHECK(back.get<Light>(backRock).height == 64.0f);
    CHECK(back.get<Light>(backRock).elevation == 20.0f);
    CHECK(back.get<ShadowCaster>(backRock).color == Color{255, 0, 0, 255});
    CHECK(back.get<Lighting>(findService(back, ServiceKind::Atmosphere)).detail == 3);

    // A detail out of range is refused.
    std::string broken = saved;
    const auto where = broken.find("\"detail\": 3");
    REQUIRE(where != std::string::npos);
    broken.replace(where, std::string("\"detail\": 3").size(), "\"detail\": 9");
    CHECK_FALSE(project::parseScene(broken, "normals.scene.json").ok());
}

TEST_CASE("Normal maps: normal maps, light heights, detail and shadow colours reach the players (protocol 17)") {
    CHECK(net::kProtocolVersion >= 17);
    Scene server;
    ensureServices(server);
    const Entity lamp = server.createEntity("Lamp");
    server.set(lamp, Transform{});
    server.set(lamp, Light{});
    server.set(lamp, Sprite{});
    server.set(lamp, ShadowCaster{});
    const Entity atmosphere = findService(server, ServiceKind::Atmosphere);
    server.set(atmosphere, Lighting{});
    Scene client = server;
    net::NetIdMap ids;
    ids.assignInitial(server);
    const net::WorldState before = net::captureWorld(server, ids, 1);
    server.get<Light>(lamp).height = 80.0f;
    server.get<Light>(lamp).elevation = 15.0f;
    server.get<Sprite>(lamp).normalMap = kRockNormals;
    server.get<ShadowCaster>(lamp).color = Color{0, 255, 0, 255};
    server.get<Lighting>(atmosphere).detail = 2;
    const net::WorldState after = net::captureWorld(server, ids, 2);
    net::ByteWriter w;
    net::writeWorldDelta(w, before, after);
    net::ByteReader r(w.data());
    auto state = net::readWorldDelta(r, before);
    REQUIRE(state);
    net::SceneReplica replica(client);
    replica.apply(state.value());
    const auto there = [&](Entity e) { return client.findById(server.get<EntityInfo>(e).id); };
    CHECK(client.get<Light>(there(lamp)).height == 80.0f);
    CHECK(client.get<Light>(there(lamp)).elevation == 15.0f);
    CHECK(client.get<Sprite>(there(lamp)).normalMap == kRockNormals);
    CHECK(client.get<ShadowCaster>(there(lamp)).color == Color{0, 255, 0, 255});
    CHECK(client.get<Lighting>(there(atmosphere)).detail == 2);
}
