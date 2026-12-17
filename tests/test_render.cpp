#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/core/Utf8.hpp"
#include "px/fontbake/FontBaker.hpp"
#include "px/project/Project.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/Particles.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/Text.hpp"
#include "px/render/TextureCache.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/text/RichText.hpp"

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace px;
using namespace px::render;
using namespace px::scene;

namespace {

// Records draw calls instead of drawing.
class RecordingRenderer final : public IRenderer2D {
public:
    struct Texture {
        int width;
        int height;
        assets::TextureFilter filter;
    };
    std::vector<Texture> textures;
    std::vector<SpriteDraw> sprites;
    std::vector<std::pair<Rect, Color>> fills;
    int destroyed = 0;

    TextureHandle createTexture(const assets::Image& image, assets::TextureFilter filter) override {
        textures.push_back({image.width, image.height, filter});
        return static_cast<TextureHandle>(textures.size());
    }
    void destroyTexture(TextureHandle) override { ++destroyed; }
    Vec2i textureSize(TextureHandle t) const override {
        return {textures[t - 1].width, textures[t - 1].height};
    }
    void beginFrame(Color) override {}
    void drawSprite(const SpriteDraw& draw) override { sprites.push_back(draw); }
    void fillRect(const Rect& rect, Color color) override { fills.push_back({rect, color}); }
    void fillRectAdditive(const Rect& rect, Color color) override {
        fills.push_back({rect, color});
        ++additiveFills;
    }
    bool lightingWorks = true;
    std::vector<Color> ambients;
    struct LightDraw {
        Vec2 centre;
        float radius;
        Color color;
    };
    std::vector<LightDraw> lights;
    int lightMaps = 0;
    int additiveFills = 0;
    bool beginLights(Vec2, Color ambient, float) override {
        if (!lightingWorks) return false;
        ambients.push_back(ambient);
        return true;
    }
    void drawLight(Vec2 centre, float radius, Color color) override { lights.push_back({centre, radius, color}); }
    void endLights() override { ++lightMaps; }
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override {}
    void endFrame() override {}
};

const assets::AssetId kTex{*Guid::parse("aaaaaaaa-0000-4000-8000-000000000001")};
const assets::AssetId kMissing{*Guid::parse("aaaaaaaa-0000-4000-8000-000000000009")};

} // namespace

TEST_CASE("Camera2D maps between world and screen") {
    Camera2D cam;
    cam.center = {100, 50};
    cam.viewport = {320, 180};
    cam.zoom = 1.0f;
    CHECK(cam.viewOrigin() == Vec2{-60, -40});
    CHECK(cam.worldToScreen({100, 50}) == Vec2{160, 90});
    CHECK(cam.screenToWorld({0, 0}) == Vec2{-60, -40});
    CHECK(cam.visibleWorldRect() == Rect{-60, -40, 320, 180});

    cam.zoom = 2.0f;
    CHECK(cam.worldToScreen({100, 50}) == Vec2{160, 90});
    CHECK(cam.visibleWorldRect() == Rect{20, 5, 160, 90});
    const Vec2 world = cam.screenToWorld({37, 81});
    const Vec2 back = cam.worldToScreen(world);
    CHECK(back.x == doctest::Approx(37.0f));
    CHECK(back.y == doctest::Approx(81.0f));

    // Pixel snapping keeps the view origin on whole screen pixels.
    cam.zoom = 1.0f;
    cam.center = {100.4f, 50.6f};
    CHECK(cam.viewOrigin() == Vec2{-60, -39});
    cam.pixelSnap = false;
    CHECK(cam.viewOrigin().x == doctest::Approx(-59.6f));
}

TEST_CASE("Scene renderer orders by layer, culls, and snaps to pixels") {
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    REQUIRE(registry.add({kTex, assets::AssetType::Texture, "tex", "tex.png", assets::TextureFilter::Nearest}).ok());
    // 1x1 PNG.
    const std::vector<std::uint8_t> png = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00,
        0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00,
        0x0D, 0x49, 0x44, 0x41, 0x54, 0x78, 0xDA, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F, 0x00, 0x05, 0x00, 0x01, 0xFF,
        0x56, 0xC7, 0x2F, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
    files.addFile("tex.png", png);

    Scene scene;
    const auto addSprite = [&](const char* name, Vec2 pos, int layer) {
        const Entity e = scene.createEntity(name);
        scene.set(e, Transform{pos});
        Sprite s;
        s.texture = kTex;
        s.layer = layer;
        s.size = {16, 16};
        s.tint = Color{static_cast<std::uint8_t>(layer + 100), 0, 0, 255};
        scene.set(e, s);
        return e;
    };
    addSprite("front", {10.3f, 10}, 5);
    addSprite("back", {20, 20}, -5);
    addSprite("offscreen", {5000, 5000}, 0);
    const Entity hidden = addSprite("hidden", {30, 30}, 0);
    scene.get<Sprite>(hidden).visible = false;

    const Entity map = scene.createEntity("map");
    scene.set(map, Transform{});
    Tilemap tm;
    tm.tileset = kTex;
    tm.width = 3;
    tm.height = 1;
    tm.tiles = {0, -1, 1};
    tm.tilesetColumns = 2;
    tm.layer = 0;
    scene.set(map, tm);

    RecordingRenderer renderer;
    TextureCache cache(renderer, files, registry);
    Camera2D cam;
    cam.center = {160, 90};
    const SceneRenderStats stats = renderScene(scene, cam, renderer, cache);

    CHECK(stats.sprites == 2);
    CHECK(stats.culledSprites == 1);
    CHECK(stats.tiles == 2);
    REQUIRE(renderer.sprites.size() == 4);
    // back (-5), tile, tile (layer 0), front (5)
    CHECK(renderer.sprites[0].tint.r == 95);
    CHECK(renderer.sprites[1].source == Rect{0, 0, 16, 16});
    CHECK(renderer.sprites[2].source == Rect{16, 0, 16, 16});
    CHECK(renderer.sprites[2].dest == Rect{32, 0, 16, 16});
    CHECK(renderer.sprites[3].tint.r == 105);
    // Sprite centred at x=10.3 with a 16px width: left edge 2.3 snaps to 2.
    CHECK(renderer.sprites[3].dest.x == doctest::Approx(2.0f));
    // The texture was loaded once and shared.
    CHECK(renderer.textures.size() == 1);
}

TEST_CASE("Missing textures render as a placeholder instead of failing") {
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    REQUIRE(registry.add({kMissing, assets::AssetType::Texture, "gone", "gone.png", assets::TextureFilter::Linear}).ok());
    RecordingRenderer renderer;
    {
        TextureCache cache(renderer, files, registry);
        const TextureHandle a = cache.get(kMissing);
        const TextureHandle b = cache.get(kMissing);
        CHECK(a == b);
        CHECK(cache.isMissing(a));
        CHECK(renderer.textures.size() == 1); // only the placeholder
        CHECK(renderer.textures[0].width == 8);
    }
    CHECK(renderer.destroyed == 1); // cache releases its textures
}

TEST_CASE("Example level renders the visible part of the level") {
    DirectoryFileSystem fs(std::string(PX_EXAMPLES_DIR) + "/platformer");
    auto manifest = project::loadProjectManifest(fs);
    REQUIRE(manifest.ok());
    auto scene = project::loadScene(fs, manifest.value(), manifest->startScene);
    REQUIRE(scene.ok());
    // As in the game: the session positions the camera on the player.
    auto created = runtime::GameSession::create(manifest.value(), std::move(scene.value()), nullptr);
    // The example scene has Script components; without a script library the session must refuse to start.
    CHECK_FALSE(created.ok());
    auto game = runtime::loadGame(fs);
    REQUIRE(game.ok());
    auto started = runtime::startSession(game.value());
    REQUIRE(started.ok());
    runtime::GameSession& session = *started.value();
    RecordingRenderer renderer;
    TextureCache cache(renderer, fs, manifest->assets);
    const Camera2D cam = cameraForScene(session.scene(), {320, 180});
    CHECK(cam.center == Vec2{160, 134}); // clamped to the level's left and bottom edges
    const SceneRenderStats stats = renderScene(session.scene(), cam, renderer, cache);
    CHECK(stats.tiles > 50);
    CHECK(stats.sprites > 3);
    CHECK(stats.culledSprites > 3);
    CHECK(renderer.textures.size() == 4); // tiles, player, coin, scenery
    for (const auto& t : renderer.textures) CHECK(t.filter == assets::TextureFilter::Nearest);
}

// --- text -----------------------------------------------------------------------------------

namespace {

// A font where every letter is 4 wide (advance 5) and 6 tall; line height 8.
project::FontData testFont() {
    project::FontData f;
    f.texture = kTex;
    f.size = 6;
    f.lineHeight = 8;
    f.ascent = 6;
    f.glyphs.push_back({U' ', {}, {}, 5});
    for (char32_t c : std::u32string(U"?ABCabcéЖ")) f.glyphs.push_back({c, {0, 0, 4, 6}, {0, 0}, 5});
    std::sort(f.glyphs.begin(), f.glyphs.end(), [](const auto& a, const auto& b) { return a.codepoint < b.codepoint; });
    return f;
}

} // namespace

TEST_CASE("UTF-8: decoding never gets stuck; broken bytes become U+FFFD") {
    const std::string text = "a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80" "b";
    std::size_t pos = 0;
    std::u32string out;
    while (pos < text.size()) out.push_back(utf8::next(text, pos));
    CHECK(out == U"aé€\U0001F600b");
    for (const std::string bad : {"\x80", "\xc3", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xff"}) {
        std::size_t p = 0;
        CHECK(utf8::next(bad, p) == utf8::kReplacement);
        CHECK(p == 1);
    }
    std::string round;
    for (char32_t c : out) utf8::append(round, c);
    CHECK(round == text);
    CHECK(utf8::truncate("a\xc3\xa9", 2) == "a");
    CHECK(utf8::truncate("abc", 5) == "abc");
}

TEST_CASE("Text layout: lines, wrapping, alignment, padding and missing letters") {
    const project::FontData font = testFont();
    auto one = layoutText(font, "AB C");
    CHECK(one.lines == 1);
    CHECK(one.size == Vec2{20, 8}); // 4 advances; the line ends on a letter
    CHECK(one.glyphs.size() == 3);
    CHECK(one.glyphs[2].dest.x == 15.0f);

    // New lines, trailing spaces not counted, unknown letters as "?", broken UTF-8 too.
    auto lines = layoutText(font, "AB  \nC\xe2\x82\xac\xff");
    CHECK(lines.lines == 2);
    CHECK(lines.size == Vec2{15, 16});
    CHECK(lines.glyphs.size() == 5);
    CHECK(lines.glyphs[2].dest.y == 8.0f);

    // Wrapping at spaces; a long word breaks where it must.
    TextLayoutOptions wrap;
    wrap.wrapWidth = 22;
    auto wrapped = layoutText(font, "AB CA BC AAAAAAAAA", wrap);
    CHECK(wrapped.lines == 6); // "AB" / "CA" / "BC" / "AAAA" / "AAAA" / "A" (three letters need 24)
    CHECK(wrapped.size.x <= 22.0f);
    // Lines end where Unicode's rules allow (docs/text.md#where-lines-break):
    // after a hyphen, between Chinese characters, but never before "。".
    auto hyphen = layoutText(font, "AB-CA", wrap);
    CHECK(hyphen.lines == 2); // "AB-" / "CA"
    CHECK(hyphen.size.x == 15.0f);
    CHECK(hyphen.glyphs[3].dest == Rect{0, 8, 4, 6});
    auto chinese = layoutText(font, "\xe4\xbd\xa0\xe5\xa5\xbd\xe4\xb8\x96\xe7\x95\x8c\xe3\x80\x82", wrap); // 你好世界。
    CHECK(chinese.lines == 2); // "你好世" / "界。" (drawn as "?")
    CHECK(chinese.glyphs[3].dest == Rect{0, 8, 4, 6});
    CHECK(chinese.size.x == 15.0f);
    // Alignment and padding.
    TextLayoutOptions centred;
    centred.align = 0.5f;
    centred.padding = 2;
    centred.lineSpacing = 1;
    auto c = layoutText(font, "ABC\nA", centred);
    CHECK(c.size == Vec2{19, 21}); // 15 + 4 wide; 8 + 1 + 8 + 4 tall
    CHECK(c.glyphs[3].dest == Rect{2 + 5, 2 + 9, 4, 6});
    CHECK(layoutText(font, "").glyphs.empty());

    CHECK(anchorFactor("top-left") == Vec2{0, 0});
    CHECK(anchorFactor("bottom-right") == Vec2{1, 1});
    CHECK(anchorFactor("top") == Vec2{0.5f, 0});
    CHECK(anchorFactor("left") == Vec2{0, 0.5f});
    CHECK(anchorFactor("center") == Vec2{0.5f, 0.5f});
}

TEST_CASE("Rich text layout: colours, bold, slanted, lines under and through words, icons") {
    const project::FontData font = testFont();
    // Colours of their own; a bold letter of a bitmap font is drawn again a picture pixel to the right.
    const text::RichText styled = text::parseRichText("A[color=red]B[/color][b]C[/b]");
    TextLayoutOptions o;
    o.rich = &styled;
    auto l = layoutText(font, "ignored when rich is set", o);
    REQUIRE(l.glyphs.size() == 4);
    CHECK_FALSE(l.glyphs[0].ownColor);
    CHECK(l.glyphs[1].ownColor);
    CHECK(l.glyphs[1].color == *text::parseTextColor("red"));
    CHECK(l.glyphs[2].dest == Rect{10, 0, 4, 6});
    CHECK(l.glyphs[3].dest == Rect{11, 0, 4, 6});
    CHECK(l.size == Vec2{16, 8}); // the bold letter moves the pen one pixel further

    // Slanted: rows 4 or more above the baseline move a pixel right.
    const text::RichText slanted = text::parseRichText("[i]A[/i]");
    o.rich = &slanted;
    auto s = layoutText(font, "", o);
    REQUIRE(s.glyphs.size() == 2);
    CHECK(s.glyphs[0].source == Rect{0, 0, 4, 3});
    CHECK(s.glyphs[0].dest == Rect{1, 0, 4, 3});
    CHECK(s.glyphs[1].source == Rect{0, 3, 4, 3});
    CHECK(s.glyphs[1].dest == Rect{0, 3, 4, 3});

    // Lines under and through words, across the spaces between them, in the words' colour.
    const text::RichText lined = text::parseRichText("[u]A B[/u] [s][color=#0000ff]C[/color][/s]");
    o.rich = &lined;
    auto u = layoutText(font, "", o);
    REQUIRE(u.decorations.size() == 2);
    CHECK(u.decorations[0].rect == Rect{0, 7, 15, 1}); // under: a pixel below the baseline
    CHECK_FALSE(u.decorations[0].ownColor);
    CHECK(u.decorations[1].rect == Rect{20, 4, 5, 1}); // through the middle of the letters
    CHECK(u.decorations[1].ownColor);
    CHECK(u.decorations[1].color == Color{0, 0, 255, 255});

    // Icons: their size from the game; centred on the letters; a tall one makes its line taller.
    const text::RichText icons = text::parseRichText("A[icon=coin]B\nC[icon=small size=4]");
    o.rich = &icons;
    o.icon = [](const text::IconRef& ref) {
        TextIcon icon;
        icon.texture = 7;
        icon.source = {0, 0, 24, 24};
        icon.size = ref.name == "coin" ? Vec2{12, 12} : Vec2{8, 8};
        return icon;
    };
    auto i = layoutText(font, "", o);
    REQUIRE(i.glyphs.size() == 5);
    CHECK(i.icons.size() == 2);
    CHECK(i.glyphs[0].dest == Rect{0, 3, 4, 6}); // A, moved down to make room above for the icon
    CHECK(i.glyphs[1].icon == 1);
    CHECK(i.glyphs[1].dest == Rect{5, 0, 12, 12});
    CHECK(i.glyphs[2].dest == Rect{17, 3, 4, 6});
    CHECK(i.glyphs[3].dest == Rect{0, 12, 4, 6}); // the next line starts below the taller one
    CHECK(i.glyphs[4].icon == 2);
    CHECK(i.glyphs[4].dest == Rect{5, 13, 4, 4}); // size=4: 4 tall, as wide as its shape
    CHECK(i.size == Vec2{22, 20});
    CHECK(i.lines == 2);
    // Without a way to find pictures: a square as tall as the letters, nothing drawn, no taller line.
    o.icon = nullptr;
    auto none = layoutText(font, "", o);
    CHECK(none.glyphs.size() == 3);
    CHECK(none.size.y == 16.0f);
    CHECK(none.glyphs[1].dest.x == 11.0f);
    // Lines break before and after icons.
    o.icon = nullptr;
    o.wrapWidth = 12;
    const text::RichText wrapIcons = text::parseRichText("AB[icon=x]");
    o.rich = &wrapIcons;
    CHECK(layoutText(font, "", o).lines == 2);

    // Plain texts lay out as before when read as rich text.
    const text::RichText plain = text::parseRichText("AB C\nA");
    TextLayoutOptions p;
    p.rich = &plain;
    auto a = layoutText(font, "", p);
    auto b = layoutText(font, "AB C\nA");
    CHECK(a.size == b.size);
    REQUIRE(a.glyphs.size() == b.glyphs.size());
    for (std::size_t g = 0; g < a.glyphs.size(); ++g)
        CHECK(a.glyphs[g].dest == b.glyphs[g].dest);
}

TEST_CASE("Rich text drawing: own colours keep the text's transparency, icons their own colours") {
    const project::FontData font = testFont();
    const text::RichText rich = text::parseRichText("[color=#ff000080]A[/color][u]B[/u][icon=coin]");
    TextLayoutOptions o;
    o.rich = &rich;
    o.icon = [](const text::IconRef&) {
        TextIcon icon;
        icon.texture = 9;
        icon.source = {0, 0, 6, 6};
        icon.size = {6, 6};
        return icon;
    };
    const TextLayout layout = layoutText(font, "", o);
    RecordingRenderer renderer;
    scene::Text text;
    text.color = {255, 255, 255, 128};
    text.shadow = {0, 0, 0, 255};
    LoadedFont loaded{&font, 3};
    drawTextLayout(renderer, loaded, layout, text, {10, 20}, 2.0f);
    // Shadows first (3 pictures and the line), then the line, then the letters and the icon.
    REQUIRE(renderer.sprites.size() == 6);
    REQUIRE(renderer.fills.size() == 2);
    CHECK(renderer.fills[0].second == Color{0, 0, 0, 255});
    CHECK(renderer.fills[1].first == Rect{20, 34, 10, 2}); // under B, a pixel below the baseline, doubled
    CHECK(renderer.fills[1].second == text.color);
    CHECK(renderer.sprites[3].tint == Color{255, 0, 0, 64}); // half of half see-through
    CHECK(renderer.sprites[3].texture == 3);
    CHECK(renderer.sprites[4].tint == text.color);
    CHECK(renderer.sprites[5].texture == 9);
    CHECK(renderer.sprites[5].tint == Color{255, 255, 255, 128});
    CHECK(renderer.sprites[5].dest == Rect{10 + 20, 20, 12, 12});
}

TEST_CASE("Text effects: letters in reading order, waves and shakes, typing out shows the first ones") {
    const project::FontData font = testFont();
    // Reading order: line breaks count; the fast plain layout counts as the rich one does.
    const auto plain = layoutText(font, "AB\r\nC");
    REQUIRE(plain.glyphs.size() == 3);
    CHECK(plain.glyphs[0].order == 0);
    CHECK(plain.glyphs[1].order == 1);
    CHECK(plain.glyphs[2].order == 3);
    CHECK(plain.effects.empty());
    const text::RichText styled = text::parseRichText("A[wave]B[/wave]\n[shake=2]C[/shake][wave=3]A[/wave]");
    TextLayoutOptions o;
    o.rich = &styled;
    const TextLayout l = layoutText(font, "", o);
    REQUIRE(l.glyphs.size() == 4);
    CHECK(l.glyphs[0].effect == 0);
    CHECK(l.glyphs[1].effect == 1);
    CHECK(l.glyphs[1].effectX == 5.0f);
    CHECK(l.glyphs[2].order == 3);
    CHECK(l.glyphs[2].effect == 2);
    CHECK(l.glyphs[3].effect == 3);
    REQUIRE(l.effects.size() == 3);
    CHECK(l.effects[0].wave == doctest::Approx(1.2f)); // a fifth of the letters' size
    CHECK(l.effects[1].shake == 2.0f);
    CHECK(l.effects[2].wave == 3.0f);
    CHECK(l.effectStep == 1.0f); // a pixel font moves by its pixels

    // A wave: a letter at the start of the line is highest a quarter of a wave in.
    const double quarter = 0.25 / static_cast<double>(l.effects[2].waveSpeed);
    CHECK(effectOffset(l, 3, 0.0f, 4, quarter) == Vec2{0, -3});
    CHECK(effectOffset(l, 3, 0.0f, 4, 0.0) == Vec2{0, 0});
    // Rounded to the font's pixels.
    CHECK(effectOffset(l, 1, 0.0f, 1, quarter) == Vec2{0, -1}); // 1.2 high
    CHECK(effectOffset(l, 0, 0.0f, 1, quarter) == Vec2{0, 0});  // no effect
    // A shake: the same everywhere at the same moment, within its size, changing over time.
    bool moved = false;
    for (int i = 0; i < 20; ++i) {
        const Vec2 a = effectOffset(l, 2, 0.0f, 3, i * 0.1);
        CHECK(a == effectOffset(l, 2, 0.0f, 3, i * 0.1));
        CHECK(std::abs(a.x) <= 2.0f);
        CHECK(std::abs(a.y) <= 2.0f);
        moved = moved || a != effectOffset(l, 2, 0.0f, 3, 0.0);
    }
    CHECK(moved);

    // Drawing: letters not typed yet are left out, a line under them only where they are typed.
    const text::RichText lined = text::parseRichText("[u]AB[/u]");
    o.rich = &lined;
    const TextLayout u = layoutText(font, "", o);
    REQUIRE(u.decorations.size() == 1);
    CHECK(u.decorations[0].parts.size() == 2);
    LoadedFont loaded{&font, 3};
    scene::Text text;
    RecordingRenderer all;
    drawTextLayout(all, loaded, u, text, {10, 20}, 2.0f);
    CHECK(all.sprites.size() == 2);
    REQUIRE(all.fills.size() == 1);
    CHECK(all.fills[0].first == Rect{10, 34, 20, 2});
    RecordingRenderer typed;
    TextMotion motion;
    motion.shown = 1;
    drawTextLayout(typed, loaded, u, text, {10, 20}, 2.0f, 1.0f, motion);
    CHECK(typed.sprites.size() == 1);
    REQUIRE(typed.fills.size() == 1);
    CHECK(typed.fills[0].first == Rect{10, 34, 10, 2});
    motion.shown = 0;
    RecordingRenderer none;
    drawTextLayout(none, loaded, u, text, {10, 20}, 2.0f, 1.0f, motion);
    CHECK(none.sprites.empty());
    CHECK(none.fills.empty());
    // A waving letter is drawn moved, the line under it with it.
    const text::RichText waving = text::parseRichText("[wave=3][u]A[/u][/wave]");
    o.rich = &waving;
    const TextLayout w = layoutText(font, "", o);
    RecordingRenderer still;
    drawTextLayout(still, loaded, w, text, {10, 20}, 2.0f);
    RecordingRenderer wave;
    TextMotion at;
    at.time = 0.25 / static_cast<double>(w.effects[0].waveSpeed);
    drawTextLayout(wave, loaded, w, text, {10, 20}, 2.0f, 1.0f, at);
    REQUIRE(wave.sprites.size() == 1);
    CHECK(wave.sprites[0].dest.y == still.sprites[0].dest.y - 6.0f);
    REQUIRE(wave.fills.size() == 1);
    CHECK(wave.fills[0].first.y == still.fills[0].first.y - 6.0f);
}

TEST_CASE("Text rendering: world texts by layer, screen texts on top, each HUD only to its player") {
    RecordingRenderer renderer;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    TextureCache textures(renderer, files, registry);
    FontCache fonts(renderer, textures, files, registry);
    const LoadedFont builtIn = fonts.builtIn();
    REQUIRE(builtIn.data != nullptr);
    CHECK(builtIn.data->size == 8);
    CHECK(builtIn.data->lineHeight == 10);
    CHECK(builtIn.data->texture.guid == kBuiltInFontTexture);
    CHECK(builtIn.data->find(U'A') != nullptr);
    CHECK(builtIn.data->find(U'Ж') != nullptr); // Cyrillic
    CHECK(builtIn.data->glyphs.size() > 500);
    CHECK(fonts.get(kMissing).data == builtIn.data); // not a font: the built-in one, reported once

    Scene scene;
    const Entity sign = scene.createEntity("Sign");
    scene.set(sign, Transform{{100, 50}});
    Text world;
    world.text = "HI";
    world.anchor = "bottom";
    world.layer = 5;
    world.background = Color{0, 0, 0, 128};
    world.padding = 1;
    scene.set(sign, world);
    const Entity behind = scene.createEntity("Behind");
    scene.set(behind, Transform{{100, 50}});
    Sprite sprite;
    sprite.texture = kMissing;
    sprite.size = {4, 4};
    sprite.layer = 10;
    scene.set(behind, sprite);

    const Entity mine = scene.createEntity("Mine");
    scene.set(mine, Transform{{0, 0}});
    scene.set(mine, Player{{}, 1, "Ada", ""});
    const Entity hud = scene.createEntity("Score", mine);
    scene.set(hud, Transform{{-4, 4}});
    Text score;
    score.text = "9";
    score.screen = true;
    score.anchor = "top-right";
    score.scale = 2;
    score.shadow = colors::black;
    scene.set(hud, score);
    const Entity theirs = scene.createEntity("Theirs");
    scene.set(theirs, Transform{});
    scene.set(theirs, Player{{}, 2, "Bo", ""});
    const Entity theirHud = scene.createEntity("Their score", theirs);
    scene.set(theirHud, Transform{});
    scene.set(theirHud, score);

    Camera2D camera;
    camera.center = {100, 50};
    camera.viewport = {320, 180};
    SceneRenderOptions options;
    options.fonts = &fonts;
    options.viewer = 1;
    const auto stats = renderScene(scene, camera, renderer, textures, options);
    CHECK(stats.texts == 2);
    // The sign's letters, then the sprite above it, then the HUD (shadow, letter).
    REQUIRE(renderer.sprites.size() == 2 + 1 + 2);
    CHECK(renderer.sprites[0].texture == builtIn.texture);
    CHECK(renderer.sprites[2].texture != builtIn.texture);
    // "HI" sits on the sign's point with the bottom of its box (padding 1).
    const TextLayout signLayout = layoutText(*builtIn.data, world);
    REQUIRE(renderer.fills.size() == 1);
    CHECK(renderer.fills[0].first == Rect{160 - signLayout.size.x / 2, 90 - signLayout.size.y, signLayout.size.x,
                                          signLayout.size.y});
    // The score: 4 px from the top-right corner, twice as big, with its shadow under it.
    const SpriteDraw& shadow = renderer.sprites[3];
    const SpriteDraw& digit = renderer.sprites[4];
    CHECK(shadow.tint == colors::black);
    CHECK(shadow.dest.x == digit.dest.x + 2);
    CHECK(digit.dest.right() <= 316.0f);
    CHECK(digit.dest.top() >= 4.0f);
    CHECK(digit.dest.w == builtIn.data->find(U'9')->source.w * 2);

    // Everyone's view (playing alone) shows both HUD texts; hidden texts are not drawn.
    renderer.sprites.clear();
    options.viewer = 0;
    scene.get<Text>(sign).visible = false;
    CHECK(renderScene(scene, camera, renderer, textures, options).texts == 2);
    options.screenTexts = false;
    CHECK(renderScene(scene, camera, renderer, textures, options).texts == 0);
}

TEST_CASE("Font baking: Press Start 2P as a pixel font, and the result loads") {
    std::ifstream in(std::string(PX_SOURCE_DIR) + "/third_party/fonts/press-start-2p/PressStart2P-Regular.ttf",
                     std::ios::binary);
    REQUIRE(in);
    std::ostringstream bytes;
    bytes << in.rdbuf();
    const std::string ttf = bytes.str();
    const auto data = std::span(reinterpret_cast<const std::uint8_t*>(ttf.data()), ttf.size());
    fontbake::BakeOptions options;
    options.pixelSize = 8;
    auto baked = fontbake::bakeFont(data, options);
    REQUIRE(baked);
    CHECK(baked->familyName == "Press Start 2P");
    CHECK(baked->font.size == 8);
    CHECK(baked->font.ascent == 8);
    const project::Glyph* a = baked->font.find(U'A');
    REQUIRE(a != nullptr);
    CHECK(a->advance == 8.0f);
    CHECK(a->source.w == 7.0f);
    CHECK(a->source.h == 7.0f);
    // Pixel mode: every pixel fully on or off.
    for (std::size_t i = 3; i < baked->image.pixels.size(); i += 4) {
        const auto alpha = baked->image.pixels[i];
        REQUIRE((alpha == 0 || alpha == 255));
    }
    // The built-in font is this, as the repository has it.
    CHECK(baked->font.glyphs.size() == builtInFontData().glyphs.size());
    baked->font.texture = kTex;
    auto png = assets::encodePng(baked->image);
    REQUIRE(png);
    auto image = assets::decodeImage(png.value(), "font.png");
    REQUIRE(image);
    CHECK(project::checkFontTexture(baked->font, {image->width, image->height}, "font"));
    auto again = project::parseFont(project::serializeFont(baked->font), "font.font.json");
    REQUIRE(again);
    CHECK(again->glyphs.size() == baked->font.glyphs.size());

    // Smooth: soft edges; not a font: an error; a size out of range: an error.
    options.smooth = true;
    options.pixelSize = 24;
    auto smooth = fontbake::bakeFont(data, options);
    REQUIRE(smooth);
    CHECK(smooth->font.size == 24);
    CHECK_FALSE(fontbake::bakeFont(std::span(data.data(), 100), {}));
    options.pixelSize = 1000;
    CHECK_FALSE(fontbake::bakeFont(data, options));
}

TEST_CASE("Avatars are drawn from one texture per look, in their pose, turned the way they face") {
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    RecordingRenderer renderer;
    TextureCache textures(renderer, files, registry);
    AvatarTextures avatars(renderer, 2);
    Scene scene;
    const auto add = [&](Vec2 pos, std::string look, std::string facing, int pose, int frame, int layer) {
        const Entity e = scene.createEntity("a");
        scene.set(e, Transform{pos});
        Avatar a;
        a.look = std::move(look);
        a.facing = std::move(facing);
        a.pose = pose;
        a.frame = frame;
        a.layer = layer;
        a.offset = {0, -4};
        scene.set(e, a);
        return e;
    };
    add({100, 100}, "s1;hat_crown", "left", 1, 2, 3);
    add({140, 100}, "s1;hat_crown", "down", 0, 1, 1);
    add({180, 100}, "", "up", 1, 0, 2);
    add({5000, 100}, "s4", "right", 0, 0, 0); // off screen
    Camera2D camera;
    camera.viewport = {320, 180};
    camera.center = {160, 90};
    SceneRenderOptions options;
    // Without avatar textures, avatars are not drawn.
    CHECK(renderScene(scene, camera, renderer, textures, options).avatars == 0);
    options.avatars = &avatars;
    const SceneRenderStats stats = renderScene(scene, camera, renderer, textures, options);
    CHECK(stats.avatars == 3);
    CHECK(stats.culledSprites == 1);
    REQUIRE(renderer.sprites.size() == 3);
    CHECK(renderer.textures.size() == 2); // two looks, two sheets of 96 x 224
    CHECK(renderer.textures[0].width == 96);
    CHECK(renderer.textures[0].height == 224);
    // Drawn by layer: the front view first, then the back, then the side.
    CHECK(renderer.sprites[0].source.y == 96.0f); // standing, from the front
    CHECK(renderer.sprites[0].source.x == 24.0f); // its second frame
    CHECK(renderer.sprites[1].source.y == 192.0f); // walking, from behind
    CHECK(renderer.sprites[2].source.y == 32.0f);  // walking, from the side
    CHECK(renderer.sprites[2].source.x == 48.0f);
    CHECK(renderer.sprites[2].flipX);              // facing left: the side view mirrored
    CHECK_FALSE(renderer.sprites[0].flipX);
    CHECK(renderer.sprites[2].dest.w == 24.0f);
    CHECK(renderer.sprites[2].dest.h == 32.0f);
    CHECK(renderer.sprites[2].dest.y == 100.0f - 4.0f - 16.0f - camera.center.y + 90.0f);
    // The newest looks are kept; older ones go.
    (void)avatars.get("s7");
    CHECK(avatars.size() == 2);
    CHECK(renderer.destroyed == 1);
}

TEST_CASE("Particles: a steady flow, bursts from entity:emit, limits, drawn by layer; gone with their emitter") {
    Scene scene;
    const Entity torch = scene.createEntity("Torch");
    scene.set(torch, Transform{{100, 100}});
    ParticleEmitter fire;
    fire.rate = 60.0f;
    fire.lifetime = 2.0f;
    fire.lifetimeVariance = 0.0f;
    fire.additive = true;
    fire.layer = 7;
    scene.set(torch, fire);
    ParticleSystem particles;
    for (int i = 0; i < 60; ++i) particles.update(scene, 1.0f / 60.0f);
    CHECK(particles.count() >= 58);
    CHECK(particles.count() <= 61);
    // A burst: only the new ones, once.
    scene.get<ParticleEmitter>(torch).emitting = false;
    scene.get<ParticleEmitter>(torch).emitted += 25;
    const std::size_t before = particles.count();
    particles.update(scene, 1.0f / 60.0f);
    CHECK(particles.count() == before + 25);
    particles.update(scene, 1.0f / 60.0f);
    CHECK(particles.count() == before + 25);
    // maxParticles caps them.
    scene.get<ParticleEmitter>(torch).maxParticles = 50;
    scene.get<ParticleEmitter>(torch).emitted += 500;
    particles.update(scene, 1.0f / 60.0f);
    CHECK(particles.count() <= 85);
    // They die after their lifetime.
    for (int i = 0; i < 150; ++i) particles.update(scene, 1.0f / 60.0f);
    CHECK(particles.count() == 0);
    // Drawn as glowing squares with the scene, only when asked to.
    scene.get<ParticleEmitter>(torch).emitting = true;
    for (int i = 0; i < 30; ++i) particles.update(scene, 1.0f / 60.0f);
    RecordingRenderer r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    TextureCache textures(r, files, registry);
    Camera2D camera;
    camera.center = {100, 100};
    camera.viewport = {320, 180};
    SceneRenderOptions options;
    auto stats = renderScene(scene, camera, r, textures, options);
    CHECK(stats.particles == 0);
    options.particles = &particles;
    stats = renderScene(scene, camera, r, textures, options);
    CHECK(stats.particles == 1);
    CHECK(r.additiveFills > 20);
    // The emitter goes: so do its particles.
    scene.destroyEntity(torch);
    particles.update(scene, 1.0f / 60.0f);
    CHECK(particles.count() == 0);
}

TEST_CASE("Lighting: a dark scene with lights where they are; none without Lighting or when turned off") {
    Scene scene;
    const Entity torch = scene.createEntity("Torch");
    scene.set(torch, Transform{{100, 100}});
    Light light;
    light.radius = 40.0f;
    light.intensity = 1.5f;
    scene.set(torch, light);
    const Entity far = scene.createEntity("Far");
    scene.set(far, Transform{{5000, 100}});
    scene.set(far, Light{});
    RecordingRenderer r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    TextureCache textures(r, files, registry);
    Camera2D camera;
    camera.center = {100, 100};
    camera.viewport = {320, 180};
    camera.zoom = 2.0f;
    auto stats = renderScene(scene, camera, r, textures);
    CHECK_FALSE(stats.lit); // no Lighting: not dark
    CHECK(r.lights.empty());
    const Entity world = scene.createEntity("World");
    Lighting dark;
    dark.ambient = Color{10, 10, 30, 255};
    scene.set(world, dark);
    stats = renderScene(scene, camera, r, textures);
    CHECK(stats.lit);
    CHECK(stats.lights == 1); // the far one is off screen
    REQUIRE(r.ambients.size() == 1);
    CHECK(r.ambients[0] == Color{10, 10, 30, 255});
    REQUIRE(r.lights.size() == 2); // 1.5: twice, each at 3/4
    CHECK(r.lights[0].centre == Vec2{160, 90});
    CHECK(r.lights[0].radius == doctest::Approx(80.0f)); // zoomed in twice
    CHECK(r.lights[0].color.a == 191);
    CHECK(r.lightMaps == 1);
    SceneRenderOptions off;
    off.lighting = false;
    stats = renderScene(scene, camera, r, textures, off);
    CHECK_FALSE(stats.lit);
    scene.get<Lighting>(world).enabled = false;
    stats = renderScene(scene, camera, r, textures);
    CHECK_FALSE(stats.lit);
    // A renderer without lighting simply skips it.
    scene.get<Lighting>(world).enabled = true;
    r.lightingWorks = false;
    stats = renderScene(scene, camera, r, textures);
    CHECK_FALSE(stats.lit);
}

TEST_CASE("Game UI: panels, bars and buttons are placed like texts; buttons are found by point and by player") {
    Scene scene;
    const Entity hud = scene.createEntity("Hud");
    scene.set(hud, Transform{{-4, 4}});
    Panel panel;
    panel.size = {60, 20};
    panel.anchor = "top-right";
    panel.borderColor = Color{255, 255, 255, 255};
    scene.set(hud, panel);
    const Entity enemy = scene.createEntity("Enemy");
    scene.set(enemy, Transform{{100, 100}});
    Bar health;
    health.value = 3.0f;
    health.max = 4.0f;
    health.size = {20, 4};
    health.offset = {0, -12};
    scene.set(enemy, health);
    const Entity shop = scene.createEntity("Shop");
    scene.set(shop, Transform{{0, -8}});
    Button button;
    button.label = "SHOP";
    button.action = "shop";
    button.size = {40, 16};
    button.anchor = "bottom";
    scene.set(shop, button);
    // A button inside player 2's character: only theirs.
    const Entity character = scene.createEntity("Hero");
    scene.set(character, Transform{{0, 0}});
    Player owner;
    owner.owner = 2;
    scene.set(character, owner);
    const Entity mine = scene.createEntity("Mine", character);
    scene.set(mine, Transform{{4, 4}});
    Button own;
    own.action = "use";
    scene.set(mine, own);

    Camera2D camera;
    camera.center = {100, 100};
    camera.viewport = {320, 180};
    // The panel hangs from the top-right corner, 4 pixels in.
    CHECK(placeBox(scene, hud, panel.size, panel.anchor, true, {}, camera) == Rect{256, 4, 60, 20});
    // The bar is centred 12 above the enemy, in the world.
    CHECK(placeBox(scene, enemy, health.size, health.anchor, false, health.offset, camera) == Rect{150, 76, 20, 4});
    // The shop button sits at the bottom middle, 8 up.
    CHECK(buttonActionAt(scene, camera, {160, 165}) == "shop");
    CHECK(buttonActionAt(scene, camera, {160, 120}).empty());
    // Player 2's own button: only for player 2 (and for views of everything).
    SceneRenderOptions two;
    two.viewer = 2;
    SceneRenderOptions three;
    three.viewer = 3;
    CHECK(buttonActionAt(scene, camera, {10, 10}, two) == "use");
    CHECK(buttonActionAt(scene, camera, {10, 10}, three).empty());
    // Disabled and hidden buttons are not found.
    scene.get<Button>(shop).enabled = false;
    CHECK(buttonActionAt(scene, camera, {160, 165}).empty());
    scene.get<Button>(shop).enabled = true;

    // Drawn: the panel with its border, the bar 3/4 full, the button.
    RecordingRenderer r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    TextureCache textures(r, files, registry);
    const auto stats = renderScene(scene, camera, r, textures, three);
    CHECK(stats.sprites >= 3);
    bool barFill = false;
    for (const auto& [rect, color] : r.fills) {
        if (rect == Rect{150, 76, 15, 4} && color == health.fillColor) barFill = true;
    }
    CHECK(barFill);
}
