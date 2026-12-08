// High-resolution mode (Milestone 38, docs/high-resolution.md): the smaller
// copies of smooth pictures (mipmaps), clean tile edges, picture detail, the
// smooth look and smooth movement.
#include <doctest.h>

#include "px/assets/Mipmaps.hpp"
#include "px/core/FileSystem.hpp"
#include "px/fontbake/FontBaker.hpp"
#include "px/project/Font.hpp"
#include "px/project/Project.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/Text.hpp"
#include "px/render/TextureCache.hpp"

#include <cmath>
#include <fstream>
#include <span>
#include <sstream>
#include <string>
#include <vector>

using namespace px;
using namespace px::render;

namespace {

assets::Image solid(int w, int h, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    assets::Image image;
    image.width = w;
    image.height = h;
    image.pixels.resize(static_cast<std::size_t>(w * h * 4));
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
        image.pixels[i] = r;
        image.pixels[i + 1] = g;
        image.pixels[i + 2] = b;
        image.pixels[i + 3] = a;
    }
    return image;
}

std::uint8_t* at(assets::Image& image, int x, int y) {
    return &image.pixels[static_cast<std::size_t>((y * image.width + x) * 4)];
}

// Keeps the pictures it is given (to look at their pixels) and what is drawn.
class PictureRenderer final : public IRenderer2D {
public:
    std::vector<assets::Image> images;
    std::vector<assets::TextureFilter> filters;
    std::vector<SpriteDraw> sprites;

    TextureHandle createTexture(const assets::Image& image, assets::TextureFilter filter) override {
        images.push_back(image);
        filters.push_back(filter);
        return static_cast<TextureHandle>(images.size());
    }
    void destroyTexture(TextureHandle) override {}
    Vec2i textureSize(TextureHandle t) const override { return {images[t - 1].width, images[t - 1].height}; }
    void beginFrame(Color) override {}
    void drawSprite(const SpriteDraw& draw) override { sprites.push_back(draw); }
    void fillRect(const Rect&, Color) override {}
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}
};

const assets::AssetId kTiles{*Guid::parse("bbbbbbbb-0000-4000-8000-000000000001")};

// Two 16 x 16 tiles side by side: red on the left, blue on the right.
assets::Image twoTiles() {
    assets::Image image = solid(32, 16, 200, 30, 30, 255);
    for (int y = 0; y < 16; ++y) {
        for (int x = 16; x < 32; ++x) {
            std::uint8_t* p = at(image, x, y);
            p[0] = 30;
            p[2] = 200;
        }
    }
    return image;
}

std::string projectJson(std::string_view assetExtra, std::string_view displayExtra) {
    return std::string(R"({"format": "px.project", "formatVersion": 2, "name": "Hi-res",
  "id": "cccccccc-0000-4000-8000-000000000001", "startScene": "cccccccc-0000-4000-8000-000000000002",
  "settings": {"display": {"virtualResolution": [1280, 720], "scaling": "letterbox")") +
           std::string(displayExtra) + R"(}},
  "assets": [
    {"id": "cccccccc-0000-4000-8000-000000000002", "type": "scene", "path": "scenes/main.scene.json"},
    {"id": "cccccccc-0000-4000-8000-000000000003", "type": "texture", "path": "assets/hero.png", "filter": "linear")" +
           std::string(assetExtra) + R"(}
  ]})";
}

} // namespace

TEST_CASE("Mipmaps: half-size copies average 2 x 2 pixels, weighted by how opaque they are") {
    // One opaque red pixel among three see-through black ones: the copy is red, a quarter opaque.
    assets::Image image = solid(2, 2, 0, 0, 0, 0);
    std::uint8_t* red = at(image, 0, 0);
    red[0] = 255;
    red[3] = 255;
    const assets::Image half = assets::halveImage(image);
    REQUIRE(half.width == 1);
    REQUIRE(half.height == 1);
    CHECK(half.pixels[0] == 255);
    CHECK(half.pixels[1] == 0);
    CHECK(half.pixels[3] == 64);

    // A one-pixel checkerboard becomes even grey: nothing left to sparkle.
    assets::Image checker = solid(16, 16, 0, 0, 0, 255);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            if ((x + y) % 2 == 0) at(checker, x, y)[0] = at(checker, x, y)[1] = at(checker, x, y)[2] = 255;
        }
    }
    const assets::Image grey = assets::halveImage(checker);
    REQUIRE(grey.width == 8);
    for (std::size_t i = 0; i < grey.pixels.size(); i += 4) {
        CHECK(grey.pixels[i] == 128);
        CHECK(grey.pixels[i + 3] == 255);
    }

    // Odd sides: every old pixel goes into exactly one new pixel (the last takes three).
    assets::Image odd = solid(5, 3, 0, 0, 0, 255);
    at(odd, 4, 2)[0] = 255; // the bottom-right corner, red
    const assets::Image small = assets::halveImage(odd);
    REQUIRE(small.width == 2);
    REQUIRE(small.height == 1);
    CHECK(small.pixels[0] == 0);
    CHECK(small.pixels[4] == (255 + 4) / 9); // one red pixel among the 3 x 3 it covers
}

TEST_CASE("Mipmaps: the copies, their sizes and the memory they take") {
    const auto levels = assets::makeMipLevels(solid(64, 16, 10, 20, 30, 255));
    const auto sizes = assets::mipLevelSizes({64, 16});
    REQUIRE(levels.size() == 6); // 32x8 16x4 8x2 4x1 2x1 1x1
    REQUIRE(sizes.size() == levels.size());
    for (std::size_t i = 0; i < levels.size(); ++i) {
        CHECK(levels[i].width == sizes[i].x);
        CHECK(levels[i].height == sizes[i].y);
        CHECK(levels[i].pixels[2] == 30); // one colour stays that colour
    }
    CHECK(sizes.back() == Vec2i{1, 1});
    // At most kMaxMipLevels - 1 copies.
    CHECK(assets::mipLevelSizes({4096, 4096}).size() == static_cast<std::size_t>(assets::kMaxMipLevels - 1));
    CHECK(assets::makeMipLevels(solid(1, 1, 0, 0, 0, 255)).empty());

    CHECK(assets::textureBytes({64, 64}, false) == 64u * 64u * 4u);
    CHECK(assets::textureBytes({64, 64}, true) == (4096u + 1024u + 256u + 64u + 16u + 4u + 1u) * 4u);
}

TEST_CASE("Mipmaps: which copy a drawing uses") {
    const Vec2i size{64, 64};
    const Rect all{};
    // Drawn at its size, or larger: the picture itself.
    CHECK(assets::mipLevelFor(all, size, {0, 0, 64, 64}, {1, 1}, 6) == 0);
    CHECK(assets::mipLevelFor(all, size, {0, 0, 200, 200}, {1, 1}, 6) == 0);
    // Half: the first copy; a quarter: the second; just under half: still the first.
    CHECK(assets::mipLevelFor(all, size, {0, 0, 32, 32}, {1, 1}, 6) == 1);
    CHECK(assets::mipLevelFor(all, size, {0, 0, 16, 16}, {1, 1}, 6) == 2);
    CHECK(assets::mipLevelFor(all, size, {0, 0, 17, 17}, {1, 1}, 6) == 1);
    // The window's scale counts: half the size on a screen with twice the pixels is the picture itself.
    CHECK(assets::mipLevelFor(all, size, {0, 0, 32, 32}, {2, 2}, 6) == 0);
    CHECK(assets::mipLevelFor(all, size, {0, 0, 16, 16}, {0.5f, 0.5f}, 6) == 3);
    // A part of the picture counts by its own size; the side that shrinks least decides.
    CHECK(assets::mipLevelFor({0, 0, 16, 16}, size, {0, 0, 4, 4}, {1, 1}, 6) == 2);
    CHECK(assets::mipLevelFor(all, size, {0, 0, 8, 64}, {1, 1}, 6) == 0);
    // No smaller than the smallest copy; nothing for empty drawings or without copies.
    CHECK(assets::mipLevelFor(all, size, {0, 0, 1, 1}, {1, 1}, 3) == 3);
    CHECK(assets::mipLevelFor(all, size, {0, 0, 0, 10}, {1, 1}, 6) == 0);
    CHECK(assets::mipLevelFor(all, size, {0, 0, 8, 8}, {1, 1}, 0) == 0);
    // Flipped drawings (negative sizes) shrink the same.
    CHECK(assets::mipLevelFor(all, size, {0, 0, -16, -16}, {1, 1}, 6) == 2);

    // The same part of the picture in a copy.
    CHECK(assets::mipSource({16, 8, 32, 16}, {64, 32}, {32, 16}) == Rect{8, 4, 16, 8});
    CHECK(assets::mipSource({}, {64, 32}, {32, 16}).empty());
}

TEST_CASE("Tile sheets: smooth tiles get a border of their own edge pixels; pixel-art tiles stay as they were") {
    MemoryFileSystem files;
    auto png = assets::encodePng(twoTiles());
    REQUIRE(png);
    files.addFile("tiles.png", png.value());

    // Pixel art: drawn from the picture itself, exactly as before.
    {
        assets::AssetRegistry registry;
        REQUIRE(registry.add({kTiles, assets::AssetType::Texture, "tiles", "tiles.png", assets::TextureFilter::Nearest})
                    .ok());
        PictureRenderer renderer;
        TextureCache cache(renderer, files, registry);
        const TileSheet sheet = cache.tiles(kTiles, {16, 16});
        CHECK(renderer.images.size() == 1);
        CHECK(sheet.stride == Vec2{16, 16});
        CHECK(sheet.inset == Vec2{0, 0});
        CHECK(sheet.source(1, 2) == Rect{16, 0, 16, 16});
        CHECK(sheet.source(3, 2) == Rect{16, 16, 16, 16}); // past the picture: as before, not checked
    }

    // Smooth: each tile in a 32 x 32 slot (16 + 8 + 8), its edges repeated around it.
    assets::AssetRegistry registry;
    assets::AssetEntry entry{kTiles, assets::AssetType::Texture, "tiles", "tiles.png", assets::TextureFilter::Linear};
    REQUIRE(registry.add(entry).ok());
    PictureRenderer renderer;
    TextureCache cache(renderer, files, registry);
    const TileSheet sheet = cache.tiles(kTiles, {16, 16});
    REQUIRE(renderer.images.size() == 1); // only the sheet: the plain picture is not loaded
    assets::Image& made = renderer.images[0];
    CHECK(renderer.filters[0] == assets::TextureFilter::Linear);
    CHECK(made.width == 64);
    CHECK(made.height == 32);
    CHECK(sheet.stride == Vec2{32, 32});
    CHECK(sheet.inset == Vec2{8, 8});
    CHECK(sheet.source(0, 2) == Rect{8, 8, 16, 16});
    CHECK(sheet.source(1, 2) == Rect{40, 8, 16, 16});
    CHECK(sheet.source(2, 2).empty()); // the picture has no second row
    // Inside the red tile's slot, right up to its border: red only, never blue.
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x)
            CHECK(at(made, x, y)[2] == 30);
    }
    // The blue tile's slot, its left border included: blue only.
    for (int y = 0; y < 32; ++y) {
        for (int x = 32; x < 64; ++x)
            CHECK(at(made, x, y)[2] == 200);
    }
    // Asked again: the same sheet; its memory counts with its smaller copies.
    CHECK(cache.tiles(kTiles, {16, 16}).texture == sheet.texture);
    CHECK(renderer.images.size() == 1);
    CHECK(cache.bytes() == assets::textureBytes({64, 32}, true));

    // A tilemap draws from the sheet.
    scene::Scene scene;
    const scene::Entity map = scene.createEntity("map");
    scene.set(map, scene::Transform{});
    scene::Tilemap tm;
    tm.tileset = kTiles;
    tm.width = 2;
    tm.height = 1;
    tm.tiles = {1, 0};
    tm.tilesetColumns = 2;
    scene.set(map, tm);
    Camera2D cam;
    cam.center = {160, 90};
    renderer.sprites.clear();
    (void)renderScene(scene, cam, renderer, cache);
    REQUIRE(renderer.sprites.size() == 2);
    CHECK(renderer.sprites[0].texture == sheet.texture);
    CHECK(renderer.sprites[0].source == Rect{40, 8, 16, 16});
    CHECK(renderer.sprites[1].source == Rect{8, 8, 16, 16});
    CHECK(renderer.sprites[1].dest == Rect{16, 0, 16, 16});
}

TEST_CASE("Picture detail: a 2x tileset's tiles are twice the tile size in the picture") {
    MemoryFileSystem files;
    auto png = assets::encodePng(twoTiles());
    REQUIRE(png);
    files.addFile("tiles.png", png.value());
    assets::AssetRegistry registry;
    assets::AssetEntry entry{kTiles, assets::AssetType::Texture, "tiles", "tiles.png", assets::TextureFilter::Nearest};
    entry.detail = 2;
    REQUIRE(registry.add(entry).ok());
    CHECK(registry.detailOf(kTiles) == 2);
    CHECK(registry.detailOf(assets::AssetId{}) == 1);
    PictureRenderer renderer;
    TextureCache cache(renderer, files, registry);
    // 8 x 8 game pixels a tile: 16 x 16 picture pixels.
    const TileSheet sheet = cache.tiles(kTiles, {8, 8});
    CHECK(sheet.cell == Vec2{16, 16});
    CHECK(sheet.source(1, 2) == Rect{16, 0, 16, 16});

    CHECK(registry.setPictureLook(kTiles, assets::TextureFilter::Linear, 4).ok());
    CHECK(registry.find(kTiles)->detail == 4);
    CHECK(registry.find(kTiles)->filter == assets::TextureFilter::Linear);
    CHECK_FALSE(registry.setPictureLook(kTiles, assets::TextureFilter::Linear, 0).ok());
    CHECK_FALSE(registry.setPictureLook(kTiles, assets::TextureFilter::Linear, assets::kMaxPictureDetail + 1).ok());
    CHECK(registry.find(kTiles)->detail == 4); // unchanged by a refused change
}

TEST_CASE("Project format: picture detail and the game's look, written only when changed") {
    auto plain = project::parseProjectManifest(projectJson("", ""), "project.json");
    REQUIRE(plain);
    CHECK(plain->settings.display.look == project::Look::Pixel);
    CHECK(plain->assets.entries()[1].detail == 1);
    const std::string text = project::serializeProjectManifest(plain.value());
    CHECK(text.find("\"detail\"") == std::string::npos);
    CHECK(text.find("\"look\"") == std::string::npos);

    auto smooth =
        project::parseProjectManifest(projectJson(R"(, "detail": 2)", R"(, "look": "smooth")"), "project.json");
    REQUIRE(smooth);
    CHECK(smooth->settings.display.look == project::Look::Smooth);
    CHECK(smooth->assets.entries()[1].detail == 2);
    auto again = project::parseProjectManifest(project::serializeProjectManifest(smooth.value()), "project.json");
    REQUIRE(again);
    CHECK(again->settings.display.look == project::Look::Smooth);
    CHECK(again->assets.entries()[1].detail == 2);

    for (const char* bad : {R"(, "detail": 0)", R"(, "detail": 9)", R"(, "detail": "2")"}) {
        auto refused = project::parseProjectManifest(projectJson(bad, ""), "project.json");
        REQUIRE_FALSE(refused);
        CHECK(refused.error().message.find("detail") != std::string::npos);
    }
    auto badLook = project::parseProjectManifest(projectJson("", R"(, "look": "blurry")"), "project.json");
    REQUIRE_FALSE(badLook);
    CHECK(badLook.error().message.find("look") != std::string::npos);
    CHECK(project::parseLook("smooth") == project::Look::Smooth);
    CHECK(project::lookName(project::Look::Pixel) == "pixel");
}

TEST_CASE("Fonts with detail: made larger, laid out at their size") {
    project::FontData font;
    font.texture = kTiles;
    font.size = 32;
    font.lineHeight = 40;
    font.ascent = 30;
    font.detail = 2;
    font.glyphs.push_back({U'A', Rect{0, 0, 20, 24}, Vec2{2, 6}, 22});
    const TextLayout layout = layoutText(font, "AA");
    REQUIRE(layout.glyphs.size() == 2);
    // Everything halved: font pixels, not picture pixels.
    CHECK(layout.glyphs[0].source == Rect{0, 0, 20, 24}); // the picture's own pixels
    CHECK(layout.glyphs[0].dest == Rect{1, 3, 10, 12});
    CHECK(layout.glyphs[1].dest.x == doctest::Approx(12.0f)); // 22 / 2 + 1
    CHECK(layout.size == Vec2{22, 20});

    // Written only when not 1, and read back.
    const std::string text = project::serializeFont(font);
    CHECK(text.find("\"detail\": 2") != std::string::npos);
    auto back = project::parseFont(text, "font.font.json");
    REQUIRE(back);
    CHECK(back->detail == 2);
    font.detail = 1;
    CHECK(project::serializeFont(font).find("detail") == std::string::npos);

    // The font maker: twice the pixels, about the same size on the screen.
    std::ifstream in(std::string(PX_SOURCE_DIR) + "/third_party/fonts/inter/Inter-SemiBold.ttf", std::ios::binary);
    REQUIRE(in);
    std::ostringstream bytes;
    bytes << in.rdbuf();
    const std::string ttf = bytes.str();
    const auto data = std::span(reinterpret_cast<const std::uint8_t*>(ttf.data()), ttf.size());
    fontbake::BakeOptions options;
    options.pixelSize = 16;
    options.smooth = true;
    auto one = fontbake::bakeFont(data, options);
    options.detail = 2;
    auto two = fontbake::bakeFont(data, options);
    REQUIRE(one);
    REQUIRE(two);
    CHECK(two->font.size == 32);
    CHECK(two->font.detail == 2);
    CHECK(two->image.width * two->image.height > 3 * one->image.width * one->image.height);
    const TextLayout a = layoutText(one->font, "Hello");
    const TextLayout b = layoutText(two->font, "Hello");
    CHECK(std::abs(a.size.x - b.size.x) <= 3.0f);
    CHECK(std::abs(a.size.y - b.size.y) <= 1.0f);
    options.detail = 9;
    CHECK_FALSE(fontbake::bakeFont(data, options).ok());
    options.detail = 8;
    options.pixelSize = 128; // 1024 picture pixels: too large
    CHECK_FALSE(fontbake::bakeFont(data, options).ok());
}

TEST_CASE("Smooth movement: things line up with the screen's pixels instead of the game's") {
    Camera2D cam;
    cam.center = {100.3f, 50.0f};
    cam.viewport = {200, 100};
    // Pixel art: whole game pixels, as always.
    CHECK(cam.snapped(1.3f) == 1.0f);
    CHECK(cam.viewOrigin().x == 0.0f);
    // The smooth look shown 2.5 times larger: steps of 1 / 2.5 game pixels.
    cam.snap = 2.5f;
    CHECK(cam.snapped(1.3f) == doctest::Approx(1.2f));
    CHECK(cam.viewOrigin().x == doctest::Approx(0.4f));
    cam.pixelSnap = false;
    CHECK(cam.snapped(1.3f) == 1.3f);

    // A sprite placed by the scene renderer lands on a screen pixel.
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    PictureRenderer renderer;
    TextureCache cache(renderer, files, registry);
    scene::Scene scene;
    const scene::Entity e = scene.createEntity("thing");
    scene.set(e, scene::Transform{{100.3f, 50.0f}});
    scene::Sprite sprite;
    sprite.size = {10, 10};
    scene.set(e, sprite);
    Camera2D camera;
    camera.center = {100, 50};
    camera.viewport = {200, 100};
    (void)renderScene(scene, camera, renderer, cache);
    REQUIRE(renderer.sprites.size() == 1);
    CHECK(renderer.sprites[0].dest.x == 95.0f); // 95.3 at whole game pixels
    renderer.sprites.clear();
    camera.snap = 4.0f;
    (void)renderScene(scene, camera, renderer, cache);
    REQUIRE(renderer.sprites.size() == 1);
    CHECK(renderer.sprites[0].dest.x == doctest::Approx(95.25f)); // the nearest quarter
}
