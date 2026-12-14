#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/fontbake/FontBaker.hpp"
#include "px/project/OutlineFont.hpp"
#include "px/render/OutlineText.hpp"
#include "px/render/Text.hpp"

#include <cmath>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace px;

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in);
    std::ostringstream bytes;
    bytes << in.rdbuf();
    return bytes.str();
}

std::span<const std::uint8_t> bytesOf(const std::string& s) {
    return std::span(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
}

std::string interPath() { return std::string(PX_SOURCE_DIR) + "/third_party/fonts/inter/Inter-SemiBold.ttf"; }

// A square letter, 10 units a side, with a square hole drawn the other way round.
project::OutlineFont squareFont() {
    using Kind = project::OutlineCommand::Kind;
    project::OutlineFont font;
    font.unitsPerEm = 16;
    font.ascent = 12;
    font.descent = 4;
    font.size = 16;
    project::OutlineGlyph space;
    space.codepoint = U' ';
    space.advance = 6;
    project::OutlineGlyph box;
    box.codepoint = U'O';
    box.advance = 12;
    box.xMin = 1;
    box.yMin = 0;
    box.xMax = 11;
    box.yMax = 10;
    box.commands = {{Kind::Move, 1, 0}, {Kind::Line, 11, 0}, {Kind::Line, 11, 10}, {Kind::Line, 1, 10},
                    {Kind::Move, 4, 3}, {Kind::Line, 4, 7},  {Kind::Line, 8, 7},   {Kind::Line, 8, 3}};
    project::OutlineGlyph question = box;
    question.codepoint = U'?';
    question.commands.resize(4);
    project::OutlineGlyph round = box;
    round.codepoint = U'V';
    round.commands = {{Kind::Move, 1, 0}, {Kind::Curve, 11, 0, 6, 10}};
    font.glyphs = {space, question, box, round}; // letters 0..3
    font.mapCharacters();
    // Kerning: one rule moving O and V together by 2 units either way round.
    project::Lookup kern;
    kern.kind = project::LookupKind::PairPosition;
    project::Subtable pairs;
    pairs.pairs = {{2, 3, {0, 0, -2}, {}}, {3, 2, {0, 0, -2}, {}}};
    kern.subtables.push_back(pairs);
    font.shaping.positions.push_back(kern);
    font.shaping.positionScripts.push_back({project::tag("DFLT"), {{project::tag("kern"), {0}}}});
    font.source = "Squares (a test)";
    return font;
}

// Where each letter of a laid-out line starts (font pixels).
std::vector<float> lettersAt(const project::FontData& data, std::string_view text) {
    std::vector<float> x;
    for (const render::PlacedGlyph& g : render::layoutText(data, text).glyphs)
        x.push_back(g.dest.x);
    return x;
}

} // namespace

TEST_CASE("Outline fonts: the file round-trips, and the decoder refuses what is wrong") {
    const project::OutlineFont font = squareFont();
    const std::vector<std::uint8_t> file = project::encodeOutlineFont(font);
    auto back = project::decodeOutlineFont(file, "square.pxfont");
    REQUIRE(back);
    CHECK(back->unitsPerEm == 16);
    CHECK(back->ascent == 12);
    CHECK(back->descent == 4);
    CHECK(back->glyphs.size() == 4);
    CHECK(back->source == "Squares (a test)");
    REQUIRE(back->find(U'O') != nullptr);
    CHECK(back->find(U'O')->commands.size() == 8);
    CHECK(back->find(U'V')->commands[1].kind == project::OutlineCommand::Kind::Curve);
    CHECK(back->find(U'V')->commands[1].cx == 6);
    CHECK(back->glyphOf(U'O') == 2);
    CHECK(back->glyphOf(U'x') == -1);
    CHECK(back->kerningPairs() == 2);
    REQUIRE(back->shaping.positions.size() == 1);
    CHECK(back->shaping.positions[0].subtables[0].pairs[0].a.advance == -2);
    CHECK(back->serial != 0);
    CHECK(project::decodeOutlineFont(file, "again.pxfont")->serial != back->serial);
    CHECK(project::encodeOutlineFont(*back) == file);

    // Every shorter file is refused; so is anything after the end.
    for (std::size_t n = 0; n < file.size(); ++n) {
        REQUIRE_FALSE(project::decodeOutlineFont(std::span(file.data(), n), "cut.pxfont"));
    }
    std::vector<std::uint8_t> longer = file;
    longer.push_back(0);
    auto extra = project::decodeOutlineFont(longer, "long.pxfont");
    REQUIRE_FALSE(extra);
    CHECK(extra.error().message.find("long.pxfont") != std::string::npos);

    const auto refused = [](project::OutlineFont f, std::string_view words) {
        INFO(words);
        auto r = project::decodeOutlineFont(project::encodeOutlineFont(f), "bad.pxfont");
        REQUIRE_FALSE(r);
        CHECK_MESSAGE(r.error().message.find(words) != std::string::npos, r.error().message);
    };
    project::OutlineFont f = font;
    std::swap(f.characters[0], f.characters[1]);
    refused(f, "out of order");
    f = font;
    f.characters[0].glyph = 9;
    refused(f, "names a letter that is not there");
    f = font;
    f.glyphs[2].commands[2].x = 30; // outside its box
    refused(f, "outside its box");
    f = font;
    f.glyphs[2].commands[0].kind = project::OutlineCommand::Kind::Line;
    refused(f, "does not start with a move");
    f = font;
    std::swap(f.shaping.positions[0].subtables[0].pairs[0], f.shaping.positions[0].subtables[0].pairs[1]);
    refused(f, "kerning pairs are out of order");
    f = font;
    f.shaping.positions[0].subtables[0].pairs[0].second = 7;
    refused(f, "names letter 7");
    f = font;
    f.shaping.positionScripts[0].features[0].lookups = {3};
    refused(f, "names a rule that is not there");
    f = font;
    f.shaping.positions[0].kind = project::LookupKind::Single;
    refused(f, "changes them");
    f = font;
    f.unitsPerEm = 4;
    refused(f, "units per em");
    f = font;
    f.characters[0].codepoint = 0xD800;
    refused(f, "not a character");

    // Random damage never crashes and never reads past the end.
    std::mt19937 random(47);
    for (int round = 0; round < 3000; ++round) {
        std::vector<std::uint8_t> damaged = file;
        const int flips = 1 + static_cast<int>(random() % 4);
        for (int i = 0; i < flips; ++i)
            damaged[random() % damaged.size()] = static_cast<std::uint8_t>(random());
        (void)project::decodeOutlineFont(damaged, "damaged.pxfont");
    }
}

TEST_CASE("Outline fonts: letters are drawn by covered area, holes stay empty, pixel art is on or off") {
    const project::OutlineFont font = squareFont();
    const project::OutlineGlyph& box = *font.find(U'O');
    REQUIRE(&box == &font.glyphs[2]);
    // One pixel a unit: a 10 x 10 square with a 4 x 4 hole.
    render::GlyphBitmap b = render::rasterizeGlyph(box, 1.0f);
    REQUIRE(b.width == 10);
    REQUIRE(b.height == 10);
    CHECK(b.left == 1);
    CHECK(b.top == 10);
    const auto at = [&](const render::GlyphBitmap& g, int x, int y) {
        return int{g.coverage[static_cast<std::size_t>(y * g.width + x)]};
    };
    int full = 0;
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            const bool hole = x >= 3 && x < 7 && y >= 3 && y < 7;
            CHECK(at(b, x, y) == (hole ? 0 : 255));
            full += at(b, x, y) == 255;
        }
    }
    CHECK(full == 100 - 16);

    // Half a pixel a unit: the edges at half pixels are half covered.
    b = render::rasterizeGlyph(box, 0.5f);
    CHECK(b.width == 6); // 0.5 .. 5.5
    CHECK(at(b, 0, 0) == 128);
    CHECK(at(b, 2, 0) == 255);
    // Pixel art: on or off at the threshold.
    b = render::rasterizeGlyph(box, 0.5f, 128);
    for (const auto c : b.coverage)
        CHECK((c == 0 || c == 255));
    CHECK(at(b, 0, 0) == 255);
    b = render::rasterizeGlyph(box, 0.5f, 129);
    CHECK(at(b, 0, 0) == 0);

    // A curve: inside its hull, and the same every time.
    const render::GlyphBitmap curve = render::rasterizeGlyph(*font.find(U'V'), 2.0f);
    CHECK(curve.width == 20);
    CHECK(curve.coverage == render::rasterizeGlyph(*font.find(U'V'), 2.0f).coverage);
    CHECK(at(curve, 10, 19) == 255); // the middle of the bottom
    CHECK(at(curve, 10, 0) == 0);    // the curve reaches half way up its control point
    // Nothing for a blank, nothing for a size of zero.
    CHECK(render::rasterizeGlyph(*font.find(U' '), 1.0f).coverage.empty());
    CHECK(render::rasterizeGlyph(box, 0.0f).coverage.empty());
}

TEST_CASE("Outline fonts: the letter picture grows as letters are needed; kerning at the size drawn") {
    project::OutlineFont font = squareFont();
    render::OutlineAtlas atlas(font, 32, 2); // 64 picture pixels an em
    CHECK(atlas.data().size == 64);
    CHECK(atlas.data().detail == 2);
    CHECK(atlas.data().ascent == 48);
    CHECK(atlas.data().lineHeight == 64);
    // The atlas's letters are the font's letters by number (what shaping gives).
    REQUIRE(atlas.data().find(1) != nullptr); // '?': always there
    CHECK(atlas.data().find(2) == nullptr);
    CHECK(atlas.add("OV O"));
    CHECK_FALSE(atlas.add("VO")); // nothing new
    const project::Glyph* o = atlas.data().find(2);
    REQUIRE(o != nullptr);
    CHECK(o->advance == 48.0f);
    CHECK(o->source.w == 40.0f);
    CHECK(o->offset.x == 4.0f);
    CHECK(o->offset.y == 48.0f - 40.0f); // its top 40 pixels above the baseline
    // Kerning at the size drawn: O V moves V 8 pixels left (2 units at 4 pixels a unit), so it
    // starts at 48 - 8 = 40 picture pixels (20 game pixels at detail 2).
    CHECK(lettersAt(atlas.data(), "OV")[1] - lettersAt(atlas.data(), "OO")[1] == -4.0f);
    CHECK_FALSE(atlas.add("x")); // not in the font: '?' is used, already there
    // The letter's pixels are in the picture, white with its coverage as alpha.
    const auto& image = atlas.image();
    const auto pixel = [&](int x, int y) {
        return &image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
                              static_cast<std::size_t>(x)) *
                             4];
    };
    const auto* corner = pixel(static_cast<int>(o->source.x), static_cast<int>(o->source.y));
    CHECK(corner[0] == 255);
    CHECK(corner[3] == 255);
    const auto* hole = pixel(static_cast<int>(o->source.x) + 20, static_cast<int>(o->source.y) + 20);
    CHECK(hole[3] == 0);

    // Many big letters: the picture grows, letters keep their places.
    font.glyphs.clear();
    font.characters.clear();
    font.shaping = {};
    for (char32_t c = U'A'; c <= U'Z'; ++c) {
        project::OutlineGlyph g = squareFont().glyphs[1];
        g.codepoint = c;
        font.glyphs.push_back(g);
    }
    font.mapCharacters();
    render::OutlineAtlas big(font, 200, 1);
    const Vec2i before{big.image().width, big.image().height};
    CHECK(big.add("A"));
    const Rect a = big.data().find(0)->source;
    CHECK(big.add("BCDEFGHIJKLMNOPQRSTUVWXYZ"));
    CHECK(big.grew());
    CHECK((big.image().width > before.x || big.image().height > before.y));
    CHECK(big.data().find(0)->source == a);
    CHECK(big.dropped() == 0);

    // Pixel art: whole pixels for letters, advances and kerning.
    font = squareFont();
    font.smooth = false;
    render::OutlineAtlas pixelArt(font, 5, 1); // 5/16 pixels a unit
    CHECK(pixelArt.add("OV"));
    CHECK(pixelArt.data().find(2)->advance == 4.0f); // 12 * 5/16 = 3.75
    // Kerning -0.625 pixels rounds to -1 (pixel art moves by whole pixels).
    CHECK(lettersAt(pixelArt.data(), "OV")[1] - lettersAt(pixelArt.data(), "OO")[1] == -1.0f);
    for (std::size_t i = 3; i < pixelArt.image().pixels.size(); i += 4) {
        const auto alpha = pixelArt.image().pixels[i];
        REQUIRE((alpha == 0 || alpha == 255));
    }
}

TEST_CASE("Outline fonts: a TrueType and an OpenType font import close to stb_truetype's own letters") {
    const std::vector<std::string> paths = {
        interPath(), std::string(PX_SOURCE_DIR) + "/third_party/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf"};
    for (const std::string& path : paths) {
        CAPTURE(path);
        const std::string ttf = readFile(path);
        auto imported = fontbake::importFont(bytesOf(ttf));
        REQUIRE(imported);
        CHECK(imported->font.glyphs.size() > 400);
        CHECK(imported->font.find(U'A') != nullptr);
        CHECK(imported->font.find(U'Ж') != nullptr);
        CHECK(imported->font.find(U' ')->commands.empty());
        CHECK(imported->font.source.find(imported->familyName) == 0);
        CHECK(imported->font.source.find("Licence") != std::string::npos);
        auto decoded = project::decodeOutlineFont(project::encodeOutlineFont(imported->font), "font.pxfont");
        REQUIRE(decoded);
        CHECK(decoded->glyphs.size() == imported->font.glyphs.size());

        // The same letters as stb_truetype draws them at 48 pixels: the same
        // size and, pixel by pixel, nearly the same coverage.
        fontbake::BakeOptions bake;
        bake.pixelSize = 48;
        bake.smooth = true;
        bake.spacing = 2;
        bake.ranges = {{U'A', U'Z'}, {U'a', U'z'}, {U'0', U'9'}};
        auto baked = fontbake::bakeFont(bytesOf(ttf), bake);
        REQUIRE(baked);
        render::OutlineAtlas atlas(imported->font, 48, 1);
        atlas.add("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789");
        double difference = 0.0;
        std::size_t pixels = 0;
        for (const project::Glyph& theirs : baked->font.glyphs) {
            const project::Glyph* ours =
                atlas.data().find(static_cast<char32_t>(imported->font.glyphOf(theirs.codepoint)));
            REQUIRE(ours != nullptr);
            CHECK(std::abs(ours->advance - theirs.advance) <= 0.5f); // stb_truetype rounds advances
            // Ours keeps the box around the outline (stb trims empty rows): compare by where they land.
            for (int y = 0; y < static_cast<int>(theirs.source.h); ++y) {
                for (int x = 0; x < static_cast<int>(theirs.source.w); ++x) {
                    const int tx = static_cast<int>(theirs.source.x) + x, ty = static_cast<int>(theirs.source.y) + y;
                    const int a =
                        baked->image
                            .pixels[(static_cast<std::size_t>(ty) * static_cast<std::size_t>(baked->image.width) +
                                     static_cast<std::size_t>(tx)) *
                                        4 +
                                    3];
                    const int ox = x + static_cast<int>(theirs.offset.x - ours->offset.x);
                    const int oy = y + static_cast<int>(theirs.offset.y - ours->offset.y);
                    int b = 0;
                    if (ox >= 0 && oy >= 0 && ox < static_cast<int>(ours->source.w) &&
                        oy < static_cast<int>(ours->source.h)) {
                        const auto& image = atlas.image();
                        b = image.pixels[(static_cast<std::size_t>(static_cast<int>(ours->source.y) + oy) *
                                              static_cast<std::size_t>(image.width) +
                                          static_cast<std::size_t>(static_cast<int>(ours->source.x) + ox)) *
                                             4 +
                                         3];
                    }
                    difference += std::abs(a - b);
                    ++pixels;
                }
            }
        }
        const double mean = difference / static_cast<double>(pixels);
        MESSAGE(path << ": mean coverage difference " << mean << " in " << pixels << " pixels");
        CHECK(mean < 3.0);
    }

    // An OpenType font with cubic curves (CFF) when the system has one.
    const std::string otf = "/usr/share/fonts/opentype/inter/Inter-Regular.otf";
    if (std::ifstream(otf).good()) {
        auto imported = fontbake::importFont(bytesOf(readFile(otf)));
        REQUIRE(imported);
        CHECK(imported->font.find(U'g')->commands.size() > 10);
    }

    // Kerning: Inter keeps its pairs in OpenType extension lookups.
    auto inter = fontbake::importFont(bytesOf(readFile(interPath())));
    REQUIRE(inter);
    CHECK(inter->font.kerningPairs() > 1000);
    render::OutlineAtlas interAtlas(inter->font, 32, 1);
    // The kerning between two letters at 32 pixels: where the second starts, less where it would.
    const auto kernOf = [&](std::string_view two) {
        interAtlas.add(two);
        const auto letter = [&](char c) {
            return interAtlas.data().find(static_cast<char32_t>(inter->font.glyphOf(static_cast<char32_t>(c))));
        };
        return lettersAt(interAtlas.data(), two)[1] - letter(two[1])->offset.x - letter(two[0])->advance;
    };
    CHECK(kernOf("AV") < 0.0f);
    CHECK(kernOf("To") < 0.0f);
    CHECK(kernOf("oo") == 0.0f);
    fontbake::ImportOptions none;
    none.kerning = false;
    CHECK(fontbake::importFont(bytesOf(readFile(interPath())), none)->font.kerningPairs() == 0);

    // Not a font; damaged fonts; options out of range.
    const std::string ttf = readFile(interPath());
    CHECK_FALSE(fontbake::importFont(std::span(bytesOf(ttf).data(), 100)));
    fontbake::ImportOptions bad;
    bad.size = 0;
    CHECK_FALSE(fontbake::importFont(bytesOf(ttf), bad));
    bad = {};
    bad.ranges = {{0x10000, 0x10010}};
    CHECK_FALSE(fontbake::importFont(bytesOf(ttf), bad)); // none of them
}

TEST_CASE("Outline fonts: texts use them at the size asked, sharp at the screen's pixels") {
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    const assets::AssetId fontId{*Guid::parse("aaaaaaaa-0000-4000-8000-000000004701")};
    const std::vector<std::uint8_t> file = project::encodeOutlineFont(squareFont());
    REQUIRE(files.writeText("fonts/square.pxfont",
                            std::string_view(reinterpret_cast<const char*>(file.data()), file.size())));
    assets::AssetEntry entry;
    entry.id = fontId;
    entry.type = assets::AssetType::Font;
    entry.name = "Square";
    entry.path = "fonts/square.pxfont";
    REQUIRE(registry.add(entry));
    CHECK(project::isOutlineFont(registry, fontId));

    class Textures final : public render::IRenderer2D {
    public:
        int created = 0, updated = 0, destroyed = 0;
        std::vector<Vec2i> sizes;
        render::TextureHandle createTexture(const assets::Image& image, assets::TextureFilter) override {
            sizes.push_back({image.width, image.height});
            return static_cast<render::TextureHandle>(++created);
        }
        void updateTexture(render::TextureHandle, const assets::Image&) override { ++updated; }
        void destroyTexture(render::TextureHandle) override { ++destroyed; }
        Vec2i textureSize(render::TextureHandle t) const override { return sizes[t - 1]; }
        void beginFrame(Color) override {}
        void drawSprite(const render::SpriteDraw&) override {}
        void fillRect(const Rect&, Color) override {}
        void drawRect(const Rect&, Color) override {}
        void drawDebugText(Vec2, std::string_view, Color) override {}
        void endFrame() override {}
    } renderer;
    render::TextureCache textures(renderer, files, registry);
    render::FontCache fonts(renderer, textures, files, registry);
    CHECK(fonts.isOutline(fontId));
    // Its own size (16) at one screen pixel a game pixel.
    const render::LoadedFont own = fonts.get(fontId);
    REQUIRE(own.data != nullptr);
    CHECK(own.data->size == 16);
    CHECK(own.data->detail == 1);
    // 24 game pixels on a screen with 2.5 screen pixels a game pixel: drawn at 3x.
    const render::LoadedFont big = fonts.get(fontId, 24.0f, 2.5f, "OV");
    CHECK(big.data->size == 72);
    CHECK(big.data->detail == 3);
    CHECK(big.data->find(2) != nullptr); // letter 2 of the square font is O
    CHECK(fonts.atlasCount() == 2);
    const int created = renderer.created;
    (void)fonts.get(fontId, 24.0f, 2.5f, "VO");
    CHECK(renderer.created == created); // nothing new
    CHECK(renderer.updated == 0);
    // Layout reads it like any font: kerning brings O and V closer.
    scene::Text text;
    text.text = "OV";
    const render::TextLayout kerned = render::layoutText(*big.data, text);
    text.text = "OO";
    const render::TextLayout plain = render::layoutText(*big.data, text);
    CHECK(kerned.size.x < plain.size.x);

    // A tweened size: pictures not drawn for a while are let go.
    for (int size = 1; size <= 40; ++size) {
        fonts.beginScene();
        (void)fonts.get(fontId, static_cast<float>(size), 1.0f, "O");
    }
    for (int i = 0; i < 130; ++i) {
        fonts.beginScene();
        (void)fonts.get(fontId, 40.0f, 1.0f, "O");
    }
    CHECK(fonts.atlasCount() <= 16);
    CHECK(renderer.destroyed > 0);

    // A broken outline font: the built-in font, reported once.
    REQUIRE(files.writeText("fonts/square.pxfont", "PXOF broken"));
    render::FontCache again(renderer, textures, files, registry);
    CHECK(again.get(fontId, 24.0f, 1.0f, "O").data == again.builtIn().data);
}
