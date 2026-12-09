// Materials (Milestone 43, docs/shaders.md): a sprite's shader works its
// picture out once and keeps it, the margin grows the sprite around its
// pivot, the multiply blend mode, broken shaders, and the frame recorder
// keeping that work in order with the drawing.
#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/FrameRecorder.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/TextureCache.hpp"
#include "px/scene/Scene.hpp"

#include <string>
#include <vector>

using namespace px;
using namespace px::render;
using namespace px::scene;

namespace {

const assets::AssetId kHero{*Guid::parse("dddddddd-0000-4000-8000-000000000001")};
const assets::AssetId kFlash{*Guid::parse("dddddddd-0000-4000-8000-000000000002")};
const assets::AssetId kWave{*Guid::parse("dddddddd-0000-4000-8000-000000000003")};
const assets::AssetId kBroken{*Guid::parse("dddddddd-0000-4000-8000-000000000004")};
const assets::AssetId kOutline{*Guid::parse("dddddddd-0000-4000-8000-000000000005")};

// A 4 x 4 picture: an opaque 2 x 2 red square in the middle, see-through around it.
assets::Image hero() {
    assets::Image image;
    image.width = 4;
    image.height = 4;
    image.pixels.assign(4 * 4 * 4, 0);
    for (int y = 1; y < 3; ++y) {
        for (int x = 1; x < 3; ++x) {
            std::uint8_t* p = &image.pixels[static_cast<std::size_t>((y * 4 + x) * 4)];
            p[0] = 200;
            p[1] = 40;
            p[2] = 20;
            p[3] = 255;
        }
    }
    return image;
}

// Keeps every picture it is given and what is drawn; shaders run on the
// processor (IRenderer2D's own bakeMaterial), like the classic renderer.
class Processor final : public IRenderer2D {
public:
    std::vector<assets::Image> images;
    std::vector<SpriteDraw> sprites;
    int updates = 0;
    int destroyed = 0;

    TextureHandle createTexture(const assets::Image& image, assets::TextureFilter) override {
        images.push_back(image);
        return static_cast<TextureHandle>(images.size());
    }
    TextureHandle createMaterialTexture(Vec2i size, assets::TextureFilter) override {
        assets::Image image;
        image.width = size.x;
        image.height = size.y;
        image.pixels.assign(static_cast<std::size_t>(size.x * size.y * 4), 0);
        images.push_back(image);
        return static_cast<TextureHandle>(images.size());
    }
    void updateTexture(TextureHandle texture, const assets::Image& image) override {
        REQUIRE(texture >= 1);
        REQUIRE(texture <= images.size());
        CHECK(images[texture - 1].width == image.width);
        images[texture - 1] = image;
        ++updates;
    }
    void destroyTexture(TextureHandle) override { ++destroyed; }
    Vec2i textureSize(TextureHandle t) const override { return {images[t - 1].width, images[t - 1].height}; }
    void beginFrame(Color) override {}
    void drawSprite(const SpriteDraw& draw) override { sprites.push_back(draw); }
    void fillRect(const Rect&, Color) override {}
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}

    [[nodiscard]] const std::uint8_t* pixel(TextureHandle t, int x, int y) const {
        const assets::Image& image = images[t - 1];
        return &image.pixels[static_cast<std::size_t>((y * image.width + x) * 4)];
    }
};

struct Project {
    MemoryFileSystem files;
    assets::AssetRegistry registry;

    Project() {
        auto png = assets::encodePng(hero());
        REQUIRE(png);
        files.addFile("hero.png", png.value());
        const auto text = [](std::string_view s) { return std::vector<std::uint8_t>(s.begin(), s.end()); };
        files.addFile("flash.shader", text("param amount = 0.5 from 0 to 1\n"
                                           "color.rgb = mix(color.rgb, vec3(1, 1, 1), amount)\n"));
        files.addFile("wave.shader", text("color.g = fract(time)\n"));
        files.addFile("broken.shader", text("color.rgb = mix(color.rgb)\n"));
        files.addFile("outline.shader",
                      text("margin 1\n"
                           "if color.a == 0 then\n"
                           "  local near = sample(uv + vec2(1, 0) * texel).a + sample(uv - vec2(1, 0) * texel).a\n"
                           "  if near > 0 then color = #ffffffff end\n"
                           "end\n"));
        REQUIRE(
            registry.add({kHero, assets::AssetType::Texture, "hero", "hero.png", assets::TextureFilter::Nearest}).ok());
        REQUIRE(registry.add({kFlash, assets::AssetType::Shader, "flash", "flash.shader"}).ok());
        REQUIRE(registry.add({kWave, assets::AssetType::Shader, "wave", "wave.shader"}).ok());
        REQUIRE(registry.add({kBroken, assets::AssetType::Shader, "broken", "broken.shader"}).ok());
        REQUIRE(registry.add({kOutline, assets::AssetType::Shader, "outline", "outline.shader"}).ok());
    }
};

Entity addHero(Scene& scene, Vec2 at, assets::AssetId shader) {
    const Entity e = scene.createEntity("hero");
    scene.set(e, Transform{at});
    Sprite s;
    s.texture = kHero;
    s.size = {4, 4};
    s.shader = shader;
    scene.set(e, s);
    return e;
}

Camera2D camera() {
    Camera2D cam;
    cam.viewport = {64, 64};
    cam.center = {32, 32};
    return cam;
}

} // namespace

TEST_CASE("Materials: a sprite's shader is worked out once, kept, and drawn in the sprite's place") {
    Project project;
    Scene scene;
    const Entity a = addHero(scene, {10, 10}, kFlash);
    addHero(scene, {30, 10}, kFlash); // the same picture, shader and settings: shares the work
    addHero(scene, {50, 10}, {});     // no shader: drawn from the picture itself

    Processor renderer;
    TextureCache cache(renderer, project.files, project.registry);
    SceneRenderStats stats = renderScene(scene, camera(), renderer, cache);
    CHECK(stats.sprites == 3);
    CHECK(stats.shaded == 2);
    CHECK(renderer.updates == 1);
    CHECK(cache.materialCount() == 1);
    REQUIRE(renderer.sprites.size() == 3);
    const TextureHandle shaded = renderer.sprites[0].texture;
    CHECK(renderer.sprites[1].texture == shaded);
    CHECK(renderer.sprites[2].texture != shaded);
    CHECK(renderer.sprites[0].source == Rect{0, 0, 4, 4});
    CHECK(renderer.sprites[0].dest == Rect{8, 8, 4, 4});
    // Half way to white (amount 0.5): (200 + 255) / 2 = 227.5 -> 228, 40 -> 148, 20 -> 138.
    const std::uint8_t* p = renderer.pixel(shaded, 1, 1);
    CHECK(p[0] == 228);
    CHECK(p[1] == 148);
    CHECK(p[2] == 138);
    CHECK(p[3] == 255);

    // Drawn again: nothing worked out again.
    renderer.sprites.clear();
    renderScene(scene, camera(), renderer, cache);
    CHECK(renderer.updates == 1);

    // A sprite's own setting makes a picture of its own.
    scene.get<Sprite>(a).shaderParams = {"amount=1"};
    renderer.sprites.clear();
    renderScene(scene, camera(), renderer, cache);
    CHECK(renderer.updates == 2);
    CHECK(cache.materialCount() == 2);
    CHECK(renderer.sprites[0].texture != renderer.sprites[1].texture);
    CHECK(renderer.pixel(renderer.sprites[0].texture, 1, 1)[1] == 255);
}

TEST_CASE("Materials: shaders that use the time are worked out again when it changes") {
    Project project;
    Scene scene;
    addHero(scene, {10, 10}, kWave);
    Processor renderer;
    TextureCache cache(renderer, project.files, project.registry);
    SceneRenderOptions options;
    options.time = 0.25;
    renderScene(scene, camera(), renderer, cache, options);
    CHECK(renderer.pixel(renderer.sprites[0].texture, 1, 1)[1] == 64); // 0.25 * 255 = 63.75
    renderScene(scene, camera(), renderer, cache, options);
    CHECK(renderer.updates == 1); // the same time: kept
    options.time = 1.5;
    renderScene(scene, camera(), renderer, cache, options);
    CHECK(renderer.updates == 2);
    CHECK(renderer.pixel(renderer.sprites[0].texture, 1, 1)[1] == 128);
}

TEST_CASE("Materials: a margin grows the sprite around its pivot; outlines reach past the frame") {
    Project project;
    Scene scene;
    const Entity e = addHero(scene, {10, 10}, kOutline);
    scene.get<Sprite>(e).pivot = {0.5f, 1.0f}; // standing on its feet
    scene.get<Transform>(e).scale = {2, 2};
    Processor renderer;
    TextureCache cache(renderer, project.files, project.registry);
    renderScene(scene, camera(), renderer, cache);
    REQUIRE(renderer.sprites.size() == 1);
    const SpriteDraw& draw = renderer.sprites[0];
    CHECK(draw.source == Rect{0, 0, 6, 6});
    // 8 x 8 game pixels plus 2 on every side, the feet still at (10, 10) + 2 below.
    CHECK(draw.dest == Rect{4, 0, 12, 12});
    CHECK(draw.pivot.x == doctest::Approx(0.5f));
    CHECK(draw.pivot.y == doctest::Approx(10.0f / 12.0f));
    // The frame sits one pixel in, so the square is at (2..3, 2..3); the
    // outline is left and right of it.
    CHECK(renderer.pixel(draw.texture, 3, 3)[0] == 200);
    CHECK(renderer.pixel(draw.texture, 0, 3)[3] == 0);
    CHECK(renderer.pixel(draw.texture, 1, 3)[0] == 255); // just left of the square
    CHECK(renderer.pixel(draw.texture, 1, 3)[3] == 255);
    CHECK(renderer.pixel(draw.texture, 4, 3)[3] == 255); // just right
    CHECK(renderer.pixel(draw.texture, 2, 1)[3] == 0);   // above: this outline looks only sideways
}

TEST_CASE("Materials: the multiply blend mode; broken shaders draw the sprite without them") {
    Project project;
    Scene scene;
    const Entity shadow = addHero(scene, {10, 10}, {});
    scene.get<Sprite>(shadow).blend = "multiply";
    scene.get<Sprite>(shadow).tint = {255, 255, 255, 128};
    const Entity glow = addHero(scene, {30, 10}, {});
    scene.get<Sprite>(glow).blend = "add";
    addHero(scene, {50, 10}, kBroken);
    Processor renderer;
    TextureCache cache(renderer, project.files, project.registry);
    const SceneRenderStats stats = renderScene(scene, camera(), renderer, cache);
    REQUIRE(renderer.sprites.size() == 3);
    // Multiply: a picture with colours times their see-through-ness, a tint's too.
    CHECK(renderer.sprites[0].blend == BlendMode::Multiply);
    CHECK(renderer.sprites[0].tint == Color{128, 128, 128, 128});
    CHECK(renderer.pixel(renderer.sprites[0].texture, 0, 0)[0] == 0);
    CHECK(renderer.pixel(renderer.sprites[0].texture, 1, 1)[0] == 200);
    // Add needs nothing worked out.
    CHECK(renderer.sprites[1].blend == BlendMode::Add);
    CHECK(renderer.sprites[1].source.empty());
    // The broken shader: the picture itself, logged once, nothing stops.
    CHECK(renderer.sprites[2].blend == BlendMode::Normal);
    CHECK(renderer.sprites[2].texture == renderer.sprites[1].texture);
    CHECK(stats.shaded == 1);
    CHECK(cache.shader(kBroken) == nullptr);
    CHECK(cache.shader(kFlash) != nullptr);
    CHECK(cache.shader({})->code.empty());

    // Studio's editor previews a new text; a broken one keeps the last good one.
    CHECK(cache.previewShader(kBroken, "color.r = 1").ok());
    REQUIRE(cache.shader(kBroken) != nullptr);
    const auto good = cache.shader(kBroken);
    CHECK_FALSE(cache.previewShader(kBroken, "color.r = ").ok());
    CHECK(cache.shader(kBroken) == good);
    cache.clear(); // assets changed: the unsaved text is still what is shown
    CHECK(cache.shader(kBroken) == good);
    cache.forgetShader(kBroken); // back to its file
    CHECK(cache.shader(kBroken) == nullptr);
}

TEST_CASE("Materials: the frame recorder keeps the work in order with the drawing") {
    Project project;
    Scene scene;
    addHero(scene, {10, 10}, kWave);
    Processor real;
    FrameRecorder recorder(real);
    TextureCache cache(real, project.files, project.registry);
    SceneRenderOptions options;
    options.time = 0.25;
    recorder.beginFrame(colors::black);
    renderScene(scene, camera(), recorder, cache, options);
    CHECK(real.updates == 0); // recorded, not done
    CHECK(real.sprites.empty());
    recorder.replay();
    CHECK(real.updates == 1);
    REQUIRE(real.sprites.size() == 1);
    CHECK(real.pixel(real.sprites[0].texture, 1, 1)[1] == 64);

    // The same time: no work recorded, but the frame differs from the one with the work.
    recorder.beginFrame(colors::black);
    renderScene(scene, camera(), recorder, cache, options);
    CHECK_FALSE(recorder.sameAsShown());
    recorder.replay();
    recorder.beginFrame(colors::black);
    renderScene(scene, camera(), recorder, cache, options);
    CHECK(recorder.sameAsShown());
    CHECK(real.updates == 1);

    // A new time: the work is recorded and the frame is drawn.
    options.time = 0.5;
    recorder.beginFrame(colors::black);
    renderScene(scene, camera(), recorder, cache, options);
    CHECK_FALSE(recorder.sameAsShown());
    recorder.replay();
    CHECK(real.updates == 2);
    CHECK(real.pixel(real.sprites.back().texture, 1, 1)[1] == 128);
}

TEST_CASE("Materials: on the processor, pictures that change with the time share a budget per scene") {
    Project project;
    assets::Image big;
    big.width = 256;
    big.height = 256;
    big.pixels.assign(256 * 256 * 4, 255);
    auto png = assets::encodePng(big);
    REQUIRE(png);
    project.files.addFile("big.png", png.value());
    const std::string heavy = "for i = 1, 60 do color.g = fract(color.g * 1.5 + time) end\n";
    project.files.addFile("heavy.shader", std::vector<std::uint8_t>(heavy.begin(), heavy.end()));
    const assets::AssetId kBig{*Guid::parse("dddddddd-0000-4000-8000-000000000010")};
    const assets::AssetId kHeavy{*Guid::parse("dddddddd-0000-4000-8000-000000000011")};
    REQUIRE(project.registry.add({kBig, assets::AssetType::Texture, "big", "big.png"}).ok());
    REQUIRE(project.registry.add({kHeavy, assets::AssetType::Shader, "heavy", "heavy.shader"}).ok());

    Scene scene;
    for (int i = 0; i < 2; ++i) {
        const Entity e = addHero(scene, {32, 16.0f + 32.0f * static_cast<float>(i)}, kHeavy);
        scene.get<Sprite>(e).texture = kBig;
        scene.get<Sprite>(e).size = {64, 32};
        scene.get<Sprite>(e).source = {0, 128.0f * static_cast<float>(i), 256, 128};
    }
    Processor renderer;
    TextureCache cache(renderer, project.files, project.registry);
    const std::uint64_t cost = shading::bakeCost(*cache.shader(kHeavy), 256, 128);
    REQUIRE(cost < kProcessorBakeSteps);
    REQUIRE(2 * cost > kProcessorBakeSteps);

    // bakesLastScene() is read after the next scene started: it tells the one before.
    SceneRenderOptions options;
    renderScene(scene, camera(), renderer, cache, options); // the first time: both, whatever the budget
    options.time = 0.1;
    renderScene(scene, camera(), renderer, cache, options); // the second waits a scene
    CHECK(cache.bakesLastScene() == 2);
    options.time = 0.2;
    renderScene(scene, camera(), renderer, cache, options); // it never waits twice in a row
    CHECK(cache.bakesLastScene() == 1);
    options.time = 0.3;
    renderScene(scene, camera(), renderer, cache, options); // waits again
    CHECK(cache.bakesLastScene() == 2);
    renderScene(scene, camera(), renderer, cache, options); // the same time: only the one that waited
    CHECK(cache.bakesLastScene() == 1);
    renderScene(scene, camera(), renderer, cache, options);
    CHECK(cache.bakesLastScene() == 1);
    CHECK(renderer.updates == 2 + 1 + 2 + 1 + 1);
}
