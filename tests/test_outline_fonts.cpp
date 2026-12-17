#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/core/Utf8.hpp"
#include "px/fontbake/FontBaker.hpp"
#include "px/project/OutlineFont.hpp"
#include "px/project/Project.hpp"
#include "px/render/OutlineText.hpp"
#include "px/render/Text.hpp"

#include <cmath>
#include <format>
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
    // Version 3 keeps the outlines packed until a letter is drawn.
    CHECK(back->find(U'O')->commands.empty());
    CHECK(back->find(U'O')->packedSteps == 8);
    CHECK(back->find(U' ')->blank());
    CHECK_FALSE(back->find(U'O')->blank());
    std::vector<project::OutlineCommand> scratch;
    const auto sameSteps = [](std::span<const project::OutlineCommand> a, std::span<const project::OutlineCommand> b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
            return x.kind == y.kind && x.x == y.x && x.y == y.y &&
                   (x.kind != project::OutlineCommand::Kind::Curve || (x.cx == y.cx && x.cy == y.cy));
        });
    };
    for (project::GlyphId i = 0; i < 4; ++i)
        CHECK(sameSteps(back->outline(i, scratch), font.glyphs[i].commands));
    const auto v = back->outline(3, scratch);
    REQUIRE(v.size() == 2);
    CHECK(v[1].kind == project::OutlineCommand::Kind::Curve);
    CHECK(v[1].cx == 6);
    CHECK(back->outline(9, scratch).empty());
    CHECK(back->glyphOf(U'O') == 2);
    CHECK(back->glyphOf(U'x') == -1);
    CHECK(back->kerningPairs() == 2);
    REQUIRE(back->shaping.positions.size() == 1);
    CHECK(back->shaping.positions[0].subtables[0].pairs[0].a.advance == -2);
    CHECK(back->serial != 0);
    CHECK(project::decodeOutlineFont(file, "again.pxfont")->serial != back->serial);
    CHECK(project::encodeOutlineFont(*back) == file);

    // Packed outlines take far fewer bytes than version 2's (a byte a step's
    // kind, two bytes a number): the square O is 8 steps.
    std::vector<std::uint8_t> packedO;
    project::packOutline(font.glyphs[2], font.glyphs[2].commands, packedO);
    CHECK(packedO.size() == 2 + 16);
    std::size_t at = 0;
    CHECK(project::unpackOutline(packedO, at, 8, font.glyphs[2], scratch).empty());
    CHECK(at == packedO.size());
    // Stray bits after the last kind, a kind 3, a number in too many bytes: refused.
    std::vector<std::uint8_t> odd;
    project::packOutline(font.glyphs[3], font.glyphs[3].commands, odd);
    odd[0] |= 0x40;
    at = 0;
    CHECK(project::unpackOutline(odd, at, 2, font.glyphs[3], scratch) == "stray bits after its steps");
    odd[0] = 0x0F; // a move, then kind 3
    at = 0;
    CHECK(project::unpackOutline(odd, at, 2, font.glyphs[3], scratch) == "an unknown outline step");
    const std::vector<std::uint8_t> long0{0x00, 0x80, 0x00, 0x00};
    at = 0;
    CHECK(project::unpackOutline(long0, at, 1, font.glyphs[3], scratch) ==
          "a point written in more bytes than it needs");
    const std::vector<std::uint8_t> long4{0x00, 0x80, 0x80, 0x80, 0x01, 0x00};
    at = 0;
    CHECK(project::unpackOutline(long4, at, 1, font.glyphs[3], scratch) == "a point written in more than three bytes");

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

TEST_CASE("Outline fonts: version 2 files are still read, and saved again as version 3 with the same letters") {
    // The top-down example's Arabic sign was made by 0.47.1 (version 2).
    std::ifstream in(std::string(PX_SOURCE_DIR) + "/examples/topdown/fonts/welcome_arabic.pxfont", std::ios::binary);
    const std::vector<std::uint8_t> file{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    REQUIRE(file.size() > 6);
    REQUIRE(file[4] == 2);
    auto v2 = project::decodeOutlineFont(file, "welcome_arabic.pxfont");
    REQUIRE(v2);
    const std::vector<std::uint8_t> again = project::encodeOutlineFont(*v2);
    CHECK(again[4] == project::kOutlineFontVersion);
    CHECK(again.size() < file.size());
    auto v3 = project::decodeOutlineFont(again, "again.pxfont");
    REQUIRE(v3);
    REQUIRE(v3->glyphs.size() == v2->glyphs.size());
    std::vector<project::OutlineCommand> scratch;
    std::size_t steps = 0;
    for (std::size_t i = 0; i < v2->glyphs.size(); ++i) {
        const auto& a = v2->glyphs[i].commands;
        const auto b = v3->outline(static_cast<project::GlyphId>(i), scratch);
        REQUIRE(a.size() == b.size());
        for (std::size_t k = 0; k < a.size(); ++k) {
            CHECK(a[k].kind == b[k].kind);
            CHECK(a[k].x == b[k].x);
            CHECK(a[k].y == b[k].y);
            if (a[k].kind == project::OutlineCommand::Kind::Curve) {
                CHECK(a[k].cx == b[k].cx);
                CHECK(a[k].cy == b[k].cy);
            }
        }
        steps += a.size();
        // The same pixels either way.
        CHECK(render::rasterizeGlyph(v2->glyphs[i], 0.05f).coverage ==
              render::rasterizeGlyph(v3->glyphs[i], b, 0.05f).coverage);
    }
    CHECK(steps > 100);
    CHECK(project::encodeOutlineFont(*v3) == again);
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

    // A font with thousands of letters (Chinese) at a large size fills the
    // picture: it lets go of its letters and starts again with those in use.
    font.glyphs.clear();
    for (char32_t c = 0x4E00; c < 0x4E00 + 400; ++c) {
        project::OutlineGlyph g = squareFont().glyphs[1];
        g.codepoint = c;
        font.glyphs.push_back(g);
    }
    font.glyphs[0].codepoint = U'?';
    font.mapCharacters();
    render::OutlineAtlas full(font, 512, 1); // letters of 321 x 321 pixels: 144 fit
    const auto letters = [](char32_t from, int n) {
        std::string s;
        for (int i = 0; i < n; ++i)
            utf8::append(s, from + static_cast<char32_t>(i));
        return s;
    };
    CHECK(full.add(letters(0x4E01, 50)));
    CHECK(full.restarts() == 0); // (the picture grew in steps, so fewer than 144 fit in it)
    full.newScene();
    CHECK(full.add(letters(0x4E01 + 100, 100)));
    CHECK(full.restarts() == 1);
    CHECK(full.grew());
    CHECK(full.dropped() == 0);
    CHECK(full.image().width == 4096);
    CHECK(full.image().height == 4096);
    CHECK(full.letters() <= 144);
    CHECK(full.data().find(0) != nullptr); // "?" is always there
    for (int i = 100; i < 200; ++i)
        CHECK(full.data().find(static_cast<char32_t>(i + 1)) != nullptr);
    CHECK(full.data().find(1) == nullptr); // let go of
    // A scene with more letters than fit: started again once, the rest not drawn.
    full.newScene();
    CHECK(full.add(letters(0x4E01 + 200, 199)));
    CHECK(full.restarts() == 2);
    CHECK(full.dropped() > 0);
    CHECK(full.letters() == 144);
    // A letter asked for again in a later scene is drawn then.
    full.newScene();
    CHECK(full.add(letters(0x4E01, 1)));
    CHECK(full.data().find(1) != nullptr);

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

TEST_CASE("Fallback fonts: letters a text's font lacks come from the next font that has them") {
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    const assets::AssetId mainId{*Guid::parse("aaaaaaaa-0000-4000-8000-000000004711")};
    const assets::AssetId otherId{*Guid::parse("aaaaaaaa-0000-4000-8000-000000004712")};
    // The other font: only "你" (a box twice as wide as the square font's O).
    project::OutlineFont other = squareFont();
    other.glyphs.resize(3);
    other.glyphs[2].codepoint = 0x4F60;
    other.glyphs[2].advance = 16;
    other.glyphs[1].codepoint = 0x4E2D; // "中" in place of "?"
    other.shaping = {};
    other.mapCharacters();
    const auto write = [&](const assets::AssetId& id, const project::OutlineFont& font, const std::string& path) {
        const std::vector<std::uint8_t> file = project::encodeOutlineFont(font);
        REQUIRE(files.writeText(path, std::string_view(reinterpret_cast<const char*>(file.data()), file.size())));
        assets::AssetEntry entry;
        entry.id = id;
        entry.type = assets::AssetType::Font;
        entry.name = path;
        entry.path = path;
        REQUIRE(registry.add(entry));
    };
    write(mainId, squareFont(), "fonts/square.pxfont");
    write(otherId, other, "fonts/other.pxfont");

    class Textures final : public render::IRenderer2D {
    public:
        int created = 0;
        std::vector<Vec2i> sizes;
        render::TextureHandle createTexture(const assets::Image& image, assets::TextureFilter) override {
            sizes.push_back({image.width, image.height});
            return static_cast<render::TextureHandle>(++created);
        }
        void updateTexture(render::TextureHandle, const assets::Image&) override {}
        void destroyTexture(render::TextureHandle) override {}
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
    const std::string text = "O\xe4\xbd\xa0"; // O你

    // Without fallback fonts the missing letter is the font's "?".
    render::LoadedFont alone = fonts.get(mainId, 16.0f, 1.0f, text);
    REQUIRE(alone.data != nullptr);
    CHECK(alone.data->fallbacks.empty());
    render::TextLayout l = render::layoutText(*alone.data, text);
    REQUIRE(l.glyphs.size() == 2);
    CHECK(l.glyphs[1].face == 0);
    CHECK(l.size.x == 24.0f); // O and "?", 12 each

    // With one, "你" is drawn from it: its own advance, its own picture, on the same line.
    fonts.setFallbacks({assets::AssetId{}, otherId, mainId, otherId});
    CHECK(fonts.fallbacks().size() == 2); // nil ids dropped
    fonts.beginScene();
    render::LoadedFont both = fonts.get(mainId, 16.0f, 1.0f, text);
    REQUIRE(both.data != nullptr);
    REQUIRE(both.data->fallbacks.size() == 1); // the text's own font is not its own fallback
    CHECK(both.textureOf(1) != render::kNoTexture);
    CHECK(both.textureOf(1) != both.textureOf(0));
    CHECK(both.textureOf(5) == render::kNoTexture);
    l = render::layoutText(*both.data, text);
    REQUIRE(l.glyphs.size() == 2);
    CHECK(l.glyphs[0].face == 0);
    CHECK(l.glyphs[1].face == 1);
    CHECK(l.glyphs[1].dest.x == 12.0f + 1.0f);
    CHECK(l.glyphs[1].dest.y == l.glyphs[0].dest.y);
    CHECK(l.size.x == 28.0f); // 12 + 16

    // A text the font covers needs no other font.
    fonts.beginScene();
    render::LoadedFont plain = fonts.get(mainId, 16.0f, 1.0f, "OV");
    CHECK(plain.data->fallbacks.empty());

    // The built-in pixel font has fallbacks too, drawn at its own size.
    fonts.beginScene();
    render::LoadedFont builtIn = fonts.get({}, 0.0f, 1.0f, "A" + text);
    REQUIRE(builtIn.data != nullptr);
    REQUIRE(builtIn.data->fallbacks.size() == 2);
    l = render::layoutText(*builtIn.data, "A" + text);
    REQUIRE(l.glyphs.size() == 3);
    CHECK(l.glyphs[0].face == 0);
    CHECK(l.glyphs[1].face == 0); // the pixel font has its own O
    CHECK(l.glyphs[2].face == 1); // 你 from the first font in the list that has it

    // Lines may end between Chinese characters drawn by a fallback font.
    fonts.beginScene();
    render::LoadedFont wrapped = fonts.get(mainId, 16.0f, 1.0f, "\xe4\xbd\xa0\xe4\xbd\xa0\xe4\xbd\xa0");
    render::TextLayoutOptions options;
    options.wrapWidth = 40.0f;
    l = render::layoutText(*wrapped.data, "\xe4\xbd\xa0\xe4\xbd\xa0\xe4\xbd\xa0", options);
    CHECK(l.lines == 2);
    CHECK(l.size.x == 32.0f);
}

TEST_CASE("Fallback fonts: the project setting lists outline fonts only, written only when set") {
    const auto manifest = [](std::string_view display, std::string_view assets) {
        return std::string(R"({"format": "px.project", "formatVersion": 2, "name": "Fonts",
  "id": "dddddddd-0000-4000-8000-000000000001", "startScene": "dddddddd-0000-4000-8000-000000000002",
  "settings": {"display": {"virtualResolution": [320, 180])") +
               std::string(display) + R"(}},
  "assets": [{"id": "dddddddd-0000-4000-8000-000000000002", "type": "scene", "path": "scenes/main.scene.json"},
             {"id": "dddddddd-0000-4000-8000-000000000003", "type": "font", "path": "fonts/a.pxfont"},
             {"id": "dddddddd-0000-4000-8000-000000000004", "type": "font", "path": "fonts/b.pxfont"})" +
               std::string(assets) + "]}";
    };
    auto none = project::parseProjectManifest(manifest("", ""), "project.json");
    REQUIRE(none);
    CHECK(none->settings.display.fallbackFonts.empty());
    CHECK(project::serializeProjectManifest(none.value()).find("fallbackFonts") == std::string::npos);

    auto two = project::parseProjectManifest(
        manifest(
            R"(, "fallbackFonts": ["dddddddd-0000-4000-8000-000000000004", "dddddddd-0000-4000-8000-000000000003"])",
            ""),
        "project.json");
    REQUIRE(two);
    REQUIRE(two->settings.display.fallbackFonts.size() == 2);
    CHECK(two->settings.display.fallbackFonts[0].toString() == "dddddddd-0000-4000-8000-000000000004");
    auto again = project::parseProjectManifest(project::serializeProjectManifest(two.value()), "project.json");
    REQUIRE(again);
    CHECK(again->settings.display.fallbackFonts == two->settings.display.fallbackFonts);

    const auto refused = [&](std::string_view display, std::string_view assets, std::string_view words) {
        auto bad = project::parseProjectManifest(manifest(display, assets), "project.json");
        REQUIRE_FALSE(bad);
        CHECK(bad.error().message.find("fallbackFonts") != std::string::npos);
        CHECK_MESSAGE(bad.error().message.find(words) != std::string::npos, bad.error().message);
    };
    refused(R"(, "fallbackFonts": "dddddddd-0000-4000-8000-000000000003")", "", "list of fonts");
    refused(R"(, "fallbackFonts": ["dddddddd-0000-4000-8000-000000000003", "dddddddd-0000-4000-8000-000000000003"])",
            "", "twice");
    refused(R"(, "fallbackFonts": ["dddddddd-0000-4000-8000-000000000009"])", "", "not listed");
    refused(R"(, "fallbackFonts": ["dddddddd-0000-4000-8000-000000000005"])",
            R"(, {"id": "dddddddd-0000-4000-8000-000000000005", "type": "font", "path": "fonts/c.font.json"})",
            "not an outline font");
    std::string many = R"(, "fallbackFonts": [)";
    for (int i = 0; i < 9; ++i)
        many += std::format(R"({}"dddddddd-0000-4000-8000-00000000001{}")", i == 0 ? "" : ", ", i);
    refused(many + "]", "", "at most 8");
}

TEST_CASE("Chinese, Japanese and Korean: big fonts import only what a game uses, and lines break between characters") {
    const std::string noto = std::string(PX_SOURCE_DIR) + "/third_party/fonts/noto/";
    const std::string sc = readFile(noto + "NotoSansSC-Regular.otf"); // OpenType with CFF outlines
    const std::string kr = readFile(noto + "NotoSansKR-Regular.otf");

    // What each font is made for (Studio's Import Font window shows these counts).
    const auto& sets = fontbake::characterSets();
    const auto counts = fontbake::charactersInSets(bytesOf(sc));
    REQUIRE(counts);
    const auto countOf = [&](const std::vector<std::size_t>& in, std::string_view start) {
        for (std::size_t i = 0; i < sets.size(); ++i)
            if (std::string_view(sets[i].name).starts_with(start)) return in[i];
        FAIL("no set ", start);
        return std::size_t{0};
    };
    CHECK(countOf(*counts, "Chinese, simplified: 3755") == 3755); // the space is shared: not counted
    CHECK(countOf(*counts, "Korean: 2350") < 100);                // the Hangul letters only, no syllables
    const auto korean = fontbake::charactersInSets(bytesOf(kr));
    REQUIRE(korean);
    CHECK(countOf(*korean, "Korean: 2350") >= 2350);
    for (const auto& set : sets) {
        if (set.big) {
            std::size_t n = 0;
            for (const auto& [first, last] : set.ranges)
                n += last - first + 1;
            CHECK_MESSAGE(n > 5000, set.name); // only the big ones are never ticked by themselves
        }
    }
    const std::u32string used = U"你好世界";
    CHECK(fontbake::fontHasCharacters(bytesOf(sc), used).value() == 4);
    CHECK(fontbake::fontHasCharacters(bytesOf(kr), std::u32string_view(U"안녕")).value() == 2);
    CHECK(fontbake::fontHasCharacters(bytesOf(sc), std::u32string_view(U"안녕")).value() == 0);

    // A sentence's characters only: a small file (the kerning's classes are
    // cut down to the letters kept), the letters drawn like the font's own.
    const std::u32string sentence = U"这是一段很长的中文句子，在框里换行。";
    fontbake::ImportOptions options;
    options.ranges = {{0x20, 0x20}};
    for (char32_t c : sentence)
        options.ranges.push_back({c, c});
    options.size = 12;
    auto imported = fontbake::importFont(bytesOf(sc), options);
    REQUIRE(imported);
    CHECK(imported->missing.empty());
    const std::vector<std::uint8_t> file = project::encodeOutlineFont(imported->font);
    CHECK(file.size() < 16 * 1024);
    auto decoded = project::decodeOutlineFont(file, "sentence.pxfont");
    REQUIRE(decoded);
    std::vector<project::OutlineCommand> scratch;
    const project::GlyphId zhong = static_cast<project::GlyphId>(decoded->glyphOf(U'中'));
    CHECK(decoded->outline(zhong, scratch).size() > 8);

    // Laid out: 12-pixel characters, 4 to a 50-pixel line, never "。" first on a line.
    render::OutlineAtlas atlas(*decoded, 12, 1);
    std::string text;
    for (char32_t c : sentence)
        utf8::append(text, c);
    atlas.add(text);
    render::TextLayoutOptions wrap;
    wrap.wrapWidth = 50.0f;
    const render::TextLayout layout = render::layoutText(atlas.data(), text, wrap);
    CHECK(layout.lines == 5); // 这是一段 / 很长的中 / 文句子， / 在框里 / 换行。
    CHECK(layout.size.x <= 50.0f);

    // Kerning cut down to the letters kept still kerns them as the whole font does.
    fontbake::ImportOptions few;
    few.ranges = {{U'A', U'A'}, {U'V', U'V'}, {U'T', U'T'}, {U'o', U'o'}};
    auto small = fontbake::importFont(bytesOf(readFile(interPath())), few);
    auto whole = fontbake::importFont(bytesOf(readFile(interPath())));
    REQUIRE(small);
    REQUIRE(whole);
    render::OutlineAtlas a(small->font, 32, 1), b(whole->font, 32, 1);
    for (std::string_view two : {"AV", "To", "VA", "oT", "AT"}) {
        a.add(two);
        b.add(two);
        CHECK(lettersAt(a.data(), two) == lettersAt(b.data(), two));
    }
    CHECK(project::encodeOutlineFont(small->font).size() < 16 * 1024);
}

namespace {

// squareFont ten times larger (160 units an em), so a bold letter grows by whole units.
project::OutlineFont bigSquareFont() {
    project::OutlineFont font = squareFont();
    font.unitsPerEm = 160;
    font.ascent = 120;
    font.descent = 40;
    for (project::OutlineGlyph& g : font.glyphs) {
        g.advance = static_cast<std::int16_t>(g.advance * 10);
        g.xMin = static_cast<std::int16_t>(g.xMin * 10);
        g.yMin = static_cast<std::int16_t>(g.yMin * 10);
        g.xMax = static_cast<std::int16_t>(g.xMax * 10);
        g.yMax = static_cast<std::int16_t>(g.yMax * 10);
        for (project::OutlineCommand& c : g.commands) {
            c.x = static_cast<std::int16_t>(c.x * 10);
            c.y = static_cast<std::int16_t>(c.y * 10);
            c.cx = static_cast<std::int16_t>(c.cx * 10);
            c.cy = static_cast<std::int16_t>(c.cy * 10);
        }
    }
    font.shaping = {};
    return font;
}

} // namespace

TEST_CASE("Rich text: bold letters of outline fonts grow outwards, slanted ones lean, holes shrink") {
    const project::OutlineFont font = bigSquareFont();
    CHECK(render::boldStrength(font) == 7); // a 24th of 160 units
    const project::OutlineGlyph& box = *font.find(U'O');
    // Bold: half the strength outwards on every side, then moved right by that half.
    const project::OutlineGlyph bold = render::styledOutline(box, box.commands, true, false, 7);
    CHECK(bold.xMin == 10);
    CHECK(bold.xMax == 117);
    CHECK(bold.yMin == -4);
    CHECK(bold.yMax == 104);
    CHECK(bold.advance == box.advance + 7);
    REQUIRE(bold.commands.size() == box.commands.size());
    // The hole (drawn the other way round) shrinks by the same amount: 40..80 becomes 47..80.
    CHECK(bold.commands[4].x == 47);
    CHECK(bold.commands[4].y == 34);
    CHECK(bold.commands[6].x == 80);
    CHECK(bold.commands[6].y == 67);
    // Slanted: a fifth of a unit to the right for each unit up; the bottom stays.
    const project::OutlineGlyph slanted = render::styledOutline(box, box.commands, false, true, 7);
    CHECK(slanted.xMin == 10);
    CHECK(slanted.xMax == 130);
    CHECK(slanted.advance == box.advance);
    CHECK(slanted.commands[2].x == 130); // (110, 100)
    CHECK(slanted.commands[0].x == 10);  // (10, 0)
    // A curve's control point moves too.
    const project::OutlineGlyph& v = *font.find(U'V');
    const project::OutlineGlyph vs = render::styledOutline(v, v.commands, false, true, 7);
    CHECK(vs.commands[1].cx == 60 + 20);

    // In a smooth font's letter picture: drawn as asked, kept apart from the plain letter.
    render::OutlineAtlas atlas(font, 16, 1);
    const auto shaped = text::shapeParagraph(font, U"O", text::Direction::Auto);
    const std::vector<std::uint32_t> styles{render::kStyleBold};
    CHECK(atlas.addGlyphs(shaped->glyphs, 0));
    CHECK(atlas.addGlyphs(shaped->glyphs, 0, styles));
    CHECK_FALSE(atlas.addGlyphs(shaped->glyphs, 0, styles)); // already there
    const project::GlyphId o = static_cast<project::GlyphId>(font.glyphOf(U'O'));
    const project::Glyph* plainO = atlas.data().find(o);
    const project::Glyph* boldO = atlas.data().find(o | render::kStyleBold);
    REQUIRE(plainO != nullptr);
    REQUIRE(boldO != nullptr);
    CHECK(boldO->source.w > plainO->source.w);
    CHECK(boldO->advance > plainO->advance);
    // Laid out: the bold letter's picture, and the pen moves further.
    const text::RichText rich = text::parseRichText("O[b]O[/b]O");
    render::TextLayoutOptions options;
    options.rich = &rich;
    const render::TextLayout layout = render::layoutText(atlas.data(), "", options);
    REQUIRE(layout.glyphs.size() == 3);
    CHECK(layout.glyphs[1].source == boldO->source);
    const float s = atlas.data().unitScale;
    CHECK(layout.glyphs[2].dest.x - layout.glyphs[0].dest.x ==
          doctest::Approx((2.0f * 120.0f + 7.0f) * s).epsilon(0.001));

    // A pixel-art font draws only plain letters: bold and slanted are made where they are drawn.
    project::OutlineFont pixel = font;
    pixel.smooth = false;
    pixel.threshold = 128;
    render::OutlineAtlas pixels(pixel, 16, 1);
    CHECK(pixels.addGlyphs(shaped->glyphs, 0, styles));
    CHECK(pixels.data().find(o | render::kStyleBold) == nullptr);
    const render::TextLayout drawn = render::layoutText(pixels.data(), "", options);
    CHECK(drawn.glyphs.size() == 4); // the bold one twice, a pixel apart
    CHECK(drawn.glyphs[2].dest.x == drawn.glyphs[1].dest.x + 1.0f);
}
