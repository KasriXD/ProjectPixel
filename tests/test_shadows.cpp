// Soft light and shadows (Milestone 45, docs/lighting.md): the shadow
// geometry worked out on the processor, the light pictures, outlines of
// pictures and tiles, the new Light and ShadowCaster fields, layers the
// darkness does not cover, and the order the renderers are asked to draw in.
#include <doctest.h>

#include "px/assets/AssetRegistry.hpp"
#include "px/core/FileSystem.hpp"
#include "px/net/Bytes.hpp"
#include "px/net/Protocol.hpp"
#include "px/net/Replication.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/FrameRecorder.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/Shadows.hpp"
#include "px/render/TextureCache.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"
#include "px/scene/Services.hpp"
#include "px/scripting/ScriptLibrary.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;
using render::Outline;

namespace {

// Whether `p` is inside the triangle (a, b, c), either way round.
bool inTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c) {
    const auto side = [](Vec2 o, Vec2 u, Vec2 v) { return (u.x - o.x) * (v.y - o.y) - (u.y - o.y) * (v.x - o.x); };
    const float d1 = side(a, b, p);
    const float d2 = side(b, c, p);
    const float d3 = side(c, a, p);
    const bool negative = d1 < 0.0f || d2 < 0.0f || d3 < 0.0f;
    const bool positive = d1 > 0.0f || d2 > 0.0f || d3 > 0.0f;
    return !(negative && positive);
}

// The darkness the triangles put on `p` (the largest alpha of those covering it, 0 to 1).
float darknessAt(const std::vector<render::GeometryVertex>& corners, Vec2 p) {
    float most = 0.0f;
    for (std::size_t i = 0; i + 2 < corners.size(); i += 3) {
        if (inTriangle(p, corners[i].position, corners[i + 1].position, corners[i + 2].position)) {
            most = std::max(most, static_cast<float>(corners[i].color.a) / 255.0f);
        }
    }
    return most;
}

bool covered(const std::vector<render::GeometryVertex>& corners, Vec2 p) { return darknessAt(corners, p) > 0.0f; }

Outline box(float x, float y, float w, float h) { return {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}; }

// Keeps the order of the lighting calls, and what is drawn meanwhile.
class Recording final : public render::IRenderer2D {
public:
    std::vector<std::string> calls;
    bool keep = true;

    render::TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override { return ++m_next; }
    void destroyTexture(render::TextureHandle) override {}
    Vec2i textureSize(render::TextureHandle) const override { return {16, 16}; }
    void beginFrame(Color) override {}
    void drawSprite(const render::SpriteDraw& d) override {
        calls.emplace_back(std::format("sprite {}", static_cast<int>(d.dest.x)));
    }
    void fillRect(const Rect&, Color) override { calls.emplace_back("rect"); }
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}
    bool beginLights(Vec2, Color, float) override {
        calls.emplace_back("lights");
        return true;
    }
    void drawLight(Vec2, float, Color) override { calls.emplace_back("light"); }
    void endLights() override { calls.emplace_back("end lights"); }
    [[nodiscard]] bool canLight() const override { return true; }
    [[nodiscard]] bool canKeepLights() const override { return keep; }
    void keepLights() override { calls.emplace_back("keep"); }
    void applyLights() override { calls.emplace_back("apply"); }
    bool beginLitLayers() override {
        calls.emplace_back("lit layers");
        return true;
    }
    void endLitLayers() override { calls.emplace_back("end lit layers"); }
    bool beginLightCells(Vec2) override {
        calls.emplace_back("cells");
        return true;
    }
    void endLightCells() override { calls.emplace_back("end cells"); }
    void addLightCell(const Rect&, Vec2) override { calls.emplace_back("add cell"); }
    void drawTriangles(render::TextureHandle, std::span<const render::GeometryVertex> corners,
                       render::BlendMode) override {
        calls.emplace_back(std::format("triangles {}", corners.size() / 3));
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

Entity sprite(Scene& scene, const char* name, Vec2 at, int layer) {
    const Entity e = scene.createEntity(name);
    scene.set(e, Transform{at});
    Sprite s;
    s.size = {16.0f, 16.0f};
    s.layer = layer;
    scene.set(e, s);
    return e;
}

std::size_t indexOf(const std::vector<std::string>& calls, const std::string& what, std::size_t from = 0) {
    const auto it = std::find(calls.begin() + static_cast<std::ptrdiff_t>(from), calls.end(), what);
    return static_cast<std::size_t>(it - calls.begin());
}

} // namespace

TEST_CASE("Shadows: a box hides what is behind it from a point light, and nothing in front") {
    const std::vector<Outline> outlines{box(100.0f, 40.0f, 20.0f, 20.0f)};
    render::ShadowShape shape;
    shape.outlines = &outlines;
    render::ShadowLight light;
    light.position = {50.0f, 50.0f};
    render::ShadowTriangles out;
    const Rect area{0.0f, 0.0f, 320.0f, 180.0f};
    render::castShadow(light, shape, area, out);
    REQUIRE_FALSE(out.solid.empty());
    CHECK(out.soft.empty()); // a light of size 0: hard edges
    CHECK(out.solid.size() % 3 == 0);
    CHECK(covered(out.solid, {200.0f, 50.0f}));        // straight behind it
    CHECK(covered(out.solid, {300.0f, 50.0f}));        // far behind it: to the edge of the area
    CHECK_FALSE(covered(out.solid, {80.0f, 50.0f}));   // between the light and the box
    CHECK_FALSE(covered(out.solid, {200.0f, 120.0f})); // off to the side
    CHECK(darknessAt(out.solid, {200.0f, 50.0f}) == doctest::Approx(1.0f));
    for (const auto& v : out.solid) {
        CHECK(v.position.x >= area.x - 0.01f);
        CHECK(v.position.x <= area.right() + 0.01f);
        CHECK(v.position.y >= area.y - 0.01f);
        CHECK(v.position.y <= area.bottom() + 0.01f);
    }

    // Half see-through: half dark.
    shape.opacity = 0.5f;
    out.clear();
    render::castShadow(light, shape, area, out);
    CHECK(darknessAt(out.solid, {200.0f, 50.0f}) == doctest::Approx(0.5f).epsilon(0.01));

    // A length: the shadow ends there.
    shape.opacity = 1.0f;
    shape.length = 30.0f;
    out.clear();
    render::castShadow(light, shape, area, out);
    CHECK(covered(out.solid, {130.0f, 50.0f}));
    CHECK_FALSE(covered(out.solid, {250.0f, 50.0f}));
}

TEST_CASE("Shadows: a big light gives soft edges; the middle stays fully dark") {
    const std::vector<Outline> outlines{box(100.0f, 40.0f, 20.0f, 20.0f)};
    render::ShadowShape shape;
    shape.outlines = &outlines;
    render::ShadowLight light;
    light.position = {50.0f, 50.0f};
    light.size = 8.0f;
    render::ShadowTriangles out;
    render::castShadow(light, shape, {0.0f, 0.0f, 320.0f, 180.0f}, out);
    CHECK_FALSE(out.soft.empty());
    CHECK(out.soft.size() % 3 == 0);
    CHECK(covered(out.solid, {200.0f, 50.0f}));
    // The edges are drawn from the penumbra picture: uvs from 0 to 1.
    for (const auto& v : out.soft) {
        CHECK(v.uv.x >= -0.001f);
        CHECK(v.uv.x <= 1.001f);
        CHECK(v.uv.y >= -0.001f);
        CHECK(v.uv.y <= 1.001f);
    }
}

TEST_CASE("Shadows: the sun's shadows all go one way") {
    const std::vector<Outline> outlines{box(100.0f, 40.0f, 20.0f, 20.0f)};
    render::ShadowShape shape;
    shape.outlines = &outlines;
    shape.length = 40.0f;
    render::ShadowLight sun;
    sun.direction = {1.0f, 0.0f}; // its light goes right
    CHECK(sun.sun());
    render::ShadowTriangles out;
    render::castShadow(sun, shape, {0.0f, 0.0f, 320.0f, 180.0f}, out);
    CHECK(covered(out.solid, {140.0f, 50.0f}));
    CHECK_FALSE(covered(out.solid, {170.0f, 50.0f})); // past its length
    CHECK_FALSE(covered(out.solid, {80.0f, 50.0f}));  // the sunny side
}

TEST_CASE("Shadows: a spotlight's cone leaves its sides dark, softly") {
    render::ShadowTriangles out;
    const Rect area{0.0f, 0.0f, 200.0f, 200.0f};
    render::coneShadow({100.0f, 100.0f}, 0.0f, 60.0f, 0.0f, area, out);
    REQUIRE_FALSE(out.empty());
    CHECK_FALSE(covered(out.solid, {150.0f, 100.0f})); // straight ahead
    CHECK(covered(out.solid, {50.0f, 100.0f}));        // behind
    CHECK(covered(out.solid, {100.0f, 150.0f}));       // to the side
    CHECK(covered(out.solid, {150.0f, 150.0f}));       // 45 degrees off: outside a 60 degree cone

    // Soft sides: the edge of the cone is drawn from the penumbra picture.
    out.clear();
    render::coneShadow({100.0f, 100.0f}, 90.0f, 90.0f, 0.5f, area, out);
    CHECK_FALSE(out.soft.empty());
    CHECK_FALSE(covered(out.solid, {100.0f, 150.0f})); // down, where it points
    CHECK(covered(out.solid, {100.0f, 50.0f}));
}

TEST_CASE("Shadows: a shape's own darkness covers its inside") {
    render::ShadowTriangles out;
    render::fillOutline(box(10.0f, 10.0f, 20.0f, 10.0f), 0.75f, {0.0f, 0.0f, 100.0f, 100.0f}, out);
    CHECK(darknessAt(out.solid, {20.0f, 15.0f}) == doctest::Approx(0.75f).epsilon(0.01));
    CHECK_FALSE(covered(out.solid, {40.0f, 15.0f}));
    // Cut to the area.
    out.clear();
    render::fillOutline(box(-10.0f, 10.0f, 20.0f, 10.0f), 1.0f, {0.0f, 0.0f, 100.0f, 100.0f}, out);
    for (const auto& v : out.solid)
        CHECK(v.position.x >= -0.01f);
}

TEST_CASE("Shadows: light pictures: soft or hard edges, bands for pixel art") {
    const assets::Image soft = render::lightPicture(1.0f, 0);
    REQUIRE(soft.width == render::kLightPictureSize);
    REQUIRE(soft.height == render::kLightPictureSize);
    const auto alpha = [](const assets::Image& image, int x, int y) {
        return image.pixels[static_cast<std::size_t>((y * image.width + x) * 4)]; // the strength is the colour
    };
    const int mid = render::kLightPictureSize / 2;
    CHECK(alpha(soft, mid, mid) > 240);
    CHECK(alpha(soft, 0, mid) < 8);
    CHECK(alpha(soft, mid + mid / 2, mid) > 40);
    CHECK(alpha(soft, mid + mid / 2, mid) < 220);

    // Hard: full almost to the edge.
    const assets::Image hard = render::lightPicture(0.0f, 0);
    CHECK(alpha(hard, mid + mid * 3 / 4, mid) > 240);
    CHECK(alpha(hard, 0, 0) == 0);

    // Bands: only a few different strengths across.
    const assets::Image bands = render::lightPicture(1.0f, 4);
    std::vector<int> seen;
    for (int x = mid; x < render::kLightPictureSize; ++x) {
        const int a = alpha(bands, x, mid);
        if (std::find(seen.begin(), seen.end(), a) == seen.end()) seen.push_back(a);
    }
    CHECK(seen.size() <= 5); // 4 bands and nothing outside
    CHECK(seen.size() >= 3);

    const assets::Image penumbra = render::penumbraPicture();
    CHECK(penumbra.width == render::kPenumbraSize);
    CHECK(penumbra.height == render::kPenumbraSize);
}

TEST_CASE("Shadows: outlines of tiles join neighbours; holes go the other way round") {
    // An L of three cells.
    const auto l = render::gridOutlines(2, 2, [](int x, int y) { return !(x == 1 && y == 1); });
    REQUIRE(l.size() == 1);
    CHECK(l[0].size() == 6); // straight runs joined: six corners
    CHECK(render::outlineArea(l[0]) == doctest::Approx(3.0f));

    // A ring: an outside and a hole.
    const auto ring = render::gridOutlines(3, 3, [](int x, int y) { return !(x == 1 && y == 1); });
    REQUIRE(ring.size() == 2);
    float total = 0.0f;
    bool hole = false;
    for (const Outline& o : ring) {
        total += render::outlineArea(o);
        hole = hole || render::outlineArea(o) < 0.0f;
    }
    CHECK(hole);
    CHECK(total == doctest::Approx(8.0f));

    // Apart: two outlines.
    CHECK(render::gridOutlines(3, 1, [](int x, int) { return x != 1; }).size() == 2);
    CHECK(render::gridOutlines(3, 1, [](int, int) { return false; }).empty());
}

TEST_CASE("Shadows: a picture's outline follows its solid pixels") {
    assets::Image image;
    image.width = 16;
    image.height = 16;
    image.pixels.assign(16 * 16 * 4, 0);
    // A solid 8 x 8 square from (4, 4), and a speck that is left out.
    for (int y = 4; y < 12; ++y) {
        for (int x = 4; x < 12; ++x)
            image.pixels[static_cast<std::size_t>((y * 16 + x) * 4 + 3)] = 255;
    }
    image.pixels[static_cast<std::size_t>((1 * 16 + 1) * 4 + 3)] = 255;
    const auto outlines = render::pictureOutlines(image, Rect{});
    REQUIRE(outlines.size() == 1);
    // From 0 to 1 across the picture: a quarter of it.
    CHECK(render::outlineArea(outlines[0]) == doctest::Approx(0.25f).epsilon(0.05));
    for (const Vec2 p : outlines[0]) {
        CHECK(p.x >= 0.24f);
        CHECK(p.x <= 0.76f);
    }
    // A frame of a sheet: only its part, from 0 to 1 across the frame.
    const auto left = render::pictureOutlines(image, Rect{0.0f, 0.0f, 8.0f, 16.0f});
    REQUIRE(left.size() == 1);
    CHECK(render::outlineArea(left[0]) == doctest::Approx(0.25f).epsilon(0.05));
}

TEST_CASE("Shadows: casters' outlines: boxes turn, circles, tiles, pictures") {
    Scene scene;
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{{50.0f, 50.0f}});
    ShadowCaster boxCaster;
    boxCaster.size = {20.0f, 10.0f};
    scene.set(crate, boxCaster);
    auto outlines = render::shadowOutlines(scene, crate);
    REQUIRE(outlines.size() == 1);
    CHECK(render::outlineArea(outlines[0]) == doctest::Approx(200.0f));

    // Turned a quarter: 10 across, 20 down.
    Transform turned{{50.0f, 50.0f}};
    turned.rotation = 90.0f;
    scene.set(crate, turned);
    outlines = render::shadowOutlines(scene, crate);
    float x0 = 1e9f;
    float x1 = -1e9f;
    for (const Vec2 p : outlines[0]) {
        x0 = std::min(x0, p.x);
        x1 = std::max(x1, p.x);
    }
    CHECK(x1 - x0 == doctest::Approx(10.0f).epsilon(0.01));

    // A circle the sprite's width.
    const Entity barrel = scene.createEntity("Barrel");
    scene.set(barrel, Transform{{100.0f, 100.0f}});
    Sprite s;
    s.size = {16.0f, 16.0f};
    scene.set(barrel, s);
    ShadowCaster round;
    round.shape = "circle";
    scene.set(barrel, round);
    outlines = render::shadowOutlines(scene, barrel);
    REQUIRE(outlines.size() == 1);
    CHECK(render::outlineArea(outlines[0]) == doctest::Approx(3.14159f * 64.0f).epsilon(0.05));

    // Without a picture: its colliders as they are, turned, of any shape.
    const Entity ramp = scene.createEntity("Ramp");
    scene.set(ramp, Transform{{200.0f, 100.0f}, 90.0f});
    PolygonCollider triangle;
    triangle.points = {{20.0f, -10.0f}, {-20.0f, 10.0f}, {20.0f, 10.0f}}; // the other way round
    scene.set(ramp, triangle);
    scene.set(ramp, CircleCollider{5.0f, {30.0f, 0.0f}});
    scene.set(ramp, ShadowCaster{});
    outlines = render::shadowOutlines(scene, ramp);
    REQUIRE(outlines.size() == 2);
    CHECK(render::outlineArea(outlines[0]) == doctest::Approx(3.14159f * 25.0f).epsilon(0.05));
    CHECK(boundsAround(outlines[0]).center().y == doctest::Approx(130.0f)); // its right, turned, is down
    CHECK(render::outlineArea(outlines[1]) == doctest::Approx(400.0f));     // clockwise again
    CHECK(boundsAround(outlines[1]).w == doctest::Approx(20.0f));
    CHECK(boundsAround(outlines[1]).h == doctest::Approx(40.0f));
    // A circle caster takes the space around them.
    scene.set(ramp, round);
    outlines = render::shadowOutlines(scene, ramp);
    REQUIRE(outlines.size() == 1);
    CHECK(boundsAround(outlines[0]).center().x == doctest::Approx(200.0f));

    // Tiles: solid ones joined, in the world.
    const Entity wall = scene.createEntity("Wall");
    scene.set(wall, Transform{{0.0f, 0.0f}});
    Tilemap map;
    map.width = 3;
    map.height = 1;
    map.tileSize = {16.0f, 16.0f};
    map.tiles = {1, 1, -1};
    scene.set(wall, map);
    ShadowCaster tiles;
    tiles.shape = "tiles";
    scene.set(wall, tiles);
    outlines = render::shadowOutlines(scene, wall);
    REQUIRE(outlines.size() == 1);
    CHECK(render::outlineArea(outlines[0]) == doctest::Approx(32.0f * 16.0f));

    // Off: no outlines are asked for by the lights (shadowOutlines still says the shape).
    tiles.opacity = 0.0f;
    scene.set(wall, tiles);
    CHECK(render::shadowOutlines(scene, wall).size() == 1);
}

TEST_CASE("Shadows: lights with shadows are drawn in cells, then added; plain ones directly") {
    Scene scene;
    ensureServices(scene);
    scene.set(findService(scene, ServiceKind::Atmosphere), Lighting{});
    const Entity lamp = scene.createEntity("Lamp");
    scene.set(lamp, Transform{{100.0f, 90.0f}});
    scene.set(lamp, Light{});
    Recording r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache textures(r, files, registry);
    render::SceneRenderOptions options;
    options.lighting = true;
    (void)render::renderScene(scene, camera(), r, textures, options);
    CHECK(indexOf(r.calls, "light") < r.calls.size());
    CHECK(indexOf(r.calls, "cells") == r.calls.size()); // nothing stops it: no cells

    // A box in its reach: a cell with the shadow's triangles.
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{{130.0f, 90.0f}});
    ShadowCaster c;
    c.size = {10.0f, 10.0f};
    scene.set(crate, c);
    r.calls.clear();
    (void)render::renderScene(scene, camera(), r, textures, options);
    const std::size_t cells = indexOf(r.calls, "cells");
    REQUIRE(cells < r.calls.size());
    const std::size_t end = indexOf(r.calls, "end cells", cells);
    CHECK(std::any_of(r.calls.begin() + static_cast<std::ptrdiff_t>(cells),
                      r.calls.begin() + static_cast<std::ptrdiff_t>(end),
                      [](const std::string& call) { return call.starts_with("triangles"); }));
    CHECK(indexOf(r.calls, "add cell", end) < indexOf(r.calls, "end lights", end));

    // Shadows off for the light: drawn plainly again.
    Light noShadows;
    noShadows.shadows = false;
    scene.set(lamp, noShadows);
    r.calls.clear();
    (void)render::renderScene(scene, camera(), r, textures, options);
    CHECK(indexOf(r.calls, "cells") == r.calls.size());
}

TEST_CASE("Shadows: layers the darkness does not cover are drawn after the light map") {
    Scene scene;
    ensureServices(scene);
    scene.set(findService(scene, ServiceKind::Atmosphere), Lighting{});
    const Entity layers = findService(scene, ServiceKind::Layers);
    const auto layer = [&](const char* name, int number, bool lit) {
        Layer l;
        l.number = number;
        l.lit = lit;
        scene.set(scene.createEntity(name, layers), l);
    };
    layer("Sky", -10, false);
    layer("Windows", 5, false);
    sprite(scene, "sky", {8.0f, 8.0f}, -10);    // drawn at x 0
    sprite(scene, "ground", {48.0f, 8.0f}, 0);  // x 40
    sprite(scene, "window", {88.0f, 8.0f}, 5);  // x 80
    sprite(scene, "front", {128.0f, 8.0f}, 10); // x 120
    Recording r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache textures(r, files, registry);
    render::SceneRenderOptions options;
    options.lighting = true;
    (void)render::renderScene(scene, camera(), r, textures, options);
    const auto& c = r.calls;
    const std::size_t keep = indexOf(c, "keep");
    const std::size_t apply = indexOf(c, "apply");
    REQUIRE(keep < c.size());
    REQUIRE(apply < c.size());
    CHECK(keep < apply);
    // The sky after the light map is laid over (bright), then the ground in a
    // lit picture of its own, then the windows, then the front in another.
    const std::size_t sky = indexOf(c, "sprite 0");
    const std::size_t ground = indexOf(c, "sprite 40");
    const std::size_t window = indexOf(c, "sprite 80");
    const std::size_t front = indexOf(c, "sprite 120");
    CHECK(apply < sky);
    const std::size_t lit1 = indexOf(c, "lit layers");
    CHECK(sky < lit1);
    CHECK(lit1 < ground);
    const std::size_t end1 = indexOf(c, "end lit layers");
    CHECK(ground < end1);
    CHECK(end1 < window);
    const std::size_t lit2 = indexOf(c, "lit layers", end1);
    CHECK(window < lit2);
    CHECK(lit2 < front);
    CHECK(indexOf(c, "end lit layers", lit2) < c.size());
    CHECK(indexOf(c, "end lights") == c.size()); // kept, not laid over the whole picture

    // A renderer that cannot keep the light map: darkness over everything, as before.
    r.keep = false;
    r.calls.clear();
    (void)render::renderScene(scene, camera(), r, textures, options);
    CHECK(indexOf(r.calls, "keep") == r.calls.size());
    CHECK(indexOf(r.calls, "sprite 120") < indexOf(r.calls, "end lights"));

    // Every layer lit (the default): one light map over everything at the end.
    r.keep = true;
    for (const Entity e : scene.entities()) {
        if (auto* l = scene.tryGet<Layer>(e)) l->lit = true;
    }
    r.calls.clear();
    (void)render::renderScene(scene, camera(), r, textures, options);
    CHECK(indexOf(r.calls, "lit layers") == r.calls.size());
    CHECK(indexOf(r.calls, "sprite 120") < indexOf(r.calls, "end lights"));
}

TEST_CASE("Shadows: the frame recorder passes cells, triangles and lit layers on in order") {
    Scene scene;
    ensureServices(scene);
    scene.set(findService(scene, ServiceKind::Atmosphere), Lighting{});
    Layer sky;
    sky.number = -10;
    sky.lit = false;
    scene.set(scene.createEntity("Sky", findService(scene, ServiceKind::Layers)), sky);
    sprite(scene, "sky", {8.0f, 8.0f}, -10);
    sprite(scene, "ground", {48.0f, 8.0f}, 0);
    const Entity lamp = scene.createEntity("Lamp");
    scene.set(lamp, Transform{{100.0f, 90.0f}});
    scene.set(lamp, Light{});
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{{130.0f, 90.0f}});
    ShadowCaster c;
    c.size = {10.0f, 10.0f};
    scene.set(crate, c);

    Recording direct;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache directTextures(direct, files, registry);
    render::SceneRenderOptions options;
    options.lighting = true;
    (void)render::renderScene(scene, camera(), direct, directTextures, options);

    Recording target;
    render::FrameRecorder recorder(target);
    render::TextureCache textures(recorder, files, registry);
    recorder.beginFrame(colors::black);
    (void)render::renderScene(scene, camera(), recorder, textures, options);
    recorder.endFrame();
    recorder.replay();
    CHECK(target.calls == direct.calls);
}

TEST_CASE("Shadows: Light and ShadowCaster fields are saved only when changed, and checked when loaded") {
    Scene scene;
    const Entity plain = scene.createEntity("Plain Lamp");
    scene.set(plain, Transform{});
    scene.set(plain, Light{});
    const std::string before = project::serializeScene(scene);
    CHECK(before.find("coneSoftness") == std::string::npos); // an old light stays as it was
    CHECK(before.find("shadowLength") == std::string::npos);

    const Entity spot = scene.createEntity("Spot");
    scene.set(spot, Transform{});
    Light l;
    l.kind = "sun";
    l.cone = 50.0f;
    l.angle = 45.0f;
    l.steps = 3;
    l.size = 0.0f;
    l.shadows = false;
    scene.set(spot, l);
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{});
    ShadowCaster c;
    c.shape = "picture";
    c.opacity = 0.4f;
    c.selfShadow = true;
    scene.set(crate, c);
    const std::string saved = project::serializeScene(scene);
    auto loaded = project::parseScene(saved, "lights.scene.json");
    REQUIRE_MESSAGE(loaded.ok(), (loaded.ok() ? "" : loaded.error().message));
    const Scene& back = loaded.value();
    const Light& backLight = back.get<Light>(back.findByName("Spot"));
    CHECK(backLight.cone == 50.0f);
    CHECK(backLight.angle == 45.0f);
    CHECK(backLight.steps == 3);
    CHECK(backLight.size == 0.0f);
    CHECK_FALSE(backLight.shadows);
    const ShadowCaster& backCaster = back.get<ShadowCaster>(back.findByName("Crate"));
    CHECK(backCaster.shape == "picture");
    CHECK(backCaster.opacity == doctest::Approx(0.4f));
    CHECK(backCaster.selfShadow);
    // Loaded and saved again: the same text (services move to the front the first time).
    const std::string again = project::serializeScene(back);
    auto twice = project::parseScene(again, "lights.scene.json");
    REQUIRE(twice.ok());
    CHECK(project::serializeScene(twice.value()) == again);

    // Unknown shapes and kinds are refused when loaded.
    for (const auto& [from, to] : {std::pair{"\"picture\"", "\"blob\""}, std::pair{"\"sun\"", "\"moon\""}}) {
        std::string broken = saved;
        const auto where = broken.find(from);
        REQUIRE(where != std::string::npos);
        broken.replace(where, std::string(from).size(), to);
        CHECK_FALSE(project::parseScene(broken, "lights.scene.json").ok());
    }
}

TEST_CASE("Shadows: scripts turn spotlights and add shadow casters") {
    Scene scene;
    const Entity lamp = scene.createEntity("Lamp");
    scene.set(lamp, Transform{});
    scene.set(lamp, Light{});
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{});
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId script{Guid(0x5AD, 1)};
    REQUIRE(library
                ->add(script, "scripts/rules.luau", R"(
local Rules = {}
function Rules:Start()
    local lamp = World.find("Lamp")
    lamp:set("Light", "cone", 40)
    lamp:set("Light", "angle", 90)
    lamp:set("Light", "kind", "sun")
    local crate = World.find("Crate")
    crate:addComponent("ShadowCaster")
    crate:set("ShadowCaster", "shape", "circle")
    crate:set("ShadowCaster", "opacity", 0.5)
    Tween.to(lamp, {["Light.coneSoftness"] = 1}, 0.05)
    Layers.get("Sky"):set("Layer", "lit", false)
end
return Rules
)")
                .ok());
    ensureServices(scene);
    Layer sky;
    sky.number = -10;
    scene.set(scene.createEntity("Sky", findService(scene, ServiceKind::Layers)), sky);
    const Entity rules = scene.createEntity("Rules");
    scene.set(rules, Scripts{{AttachedScript{script, {}}}});
    project::ProjectManifest m;
    m.name = "Shadows";
    auto session = runtime::GameSession::create(m, std::move(scene), library);
    REQUIRE(session.ok());
    auto& s = *session.value();
    for (int i = 0; i < 10; ++i)
        s.tick();
    CHECK(s.state().scriptErrors == 0);
    const Scene& w = s.scene();
    const Light& light = w.get<Light>(w.findByName("Lamp"));
    CHECK(light.cone == 40.0f);
    CHECK(light.angle == 90.0f);
    CHECK(light.kind == "sun");
    CHECK(light.coneSoftness == doctest::Approx(1.0f));
    CHECK_FALSE(w.get<Layer>(w.findByName("Sky")).lit);
    REQUIRE(w.tryGet<ShadowCaster>(w.findByName("Crate")) != nullptr);
    CHECK(w.get<ShadowCaster>(w.findByName("Crate")).shape == "circle");
    CHECK(w.get<ShadowCaster>(w.findByName("Crate")).opacity == doctest::Approx(0.5f));
}

TEST_CASE("Shadows: Light shapes, shadow casters and unlit layers reach the players (protocol 16)") {
    CHECK(net::kProtocolVersion >= 16);
    Scene server;
    ensureServices(server);
    const Entity lamp = server.createEntity("Lamp");
    server.set(lamp, Transform{});
    server.set(lamp, Light{});
    const Entity crate = server.createEntity("Crate");
    server.set(crate, Transform{});
    server.set(crate, ShadowCaster{});
    Layer sky;
    sky.number = -5;
    const Entity skyLayer = server.createEntity("Sky", findService(server, ServiceKind::Layers));
    server.set(skyLayer, sky);
    Scene client = server;
    net::NetIdMap ids;
    ids.assignInitial(server);
    const net::WorldState before = net::captureWorld(server, ids, 1);
    Light& light = server.get<Light>(lamp);
    light.cone = 30.0f;
    light.softness = 0.25f;
    light.kind = "sun";
    server.get<ShadowCaster>(crate).shape = "circle";
    server.get<ShadowCaster>(crate).opacity = 0.5f;
    server.get<Layer>(skyLayer).lit = false;
    const net::WorldState after = net::captureWorld(server, ids, 2);
    net::ByteWriter w;
    net::writeWorldDelta(w, before, after);
    net::ByteReader r(w.data());
    auto state = net::readWorldDelta(r, before);
    REQUIRE(state);
    net::SceneReplica replica(client);
    replica.apply(state.value());
    const auto there = [&](Entity e) { return client.findById(server.get<EntityInfo>(e).id); };
    CHECK(client.get<Light>(there(lamp)).cone == 30.0f);
    CHECK(client.get<Light>(there(lamp)).softness == doctest::Approx(0.25f));
    CHECK(client.get<Light>(there(lamp)).kind == "sun");
    CHECK(client.get<ShadowCaster>(there(crate)).shape == "circle");
    CHECK(client.get<ShadowCaster>(there(crate)).opacity == doctest::Approx(0.5f));
    CHECK_FALSE(client.get<Layer>(there(skyLayer)).lit);
}
