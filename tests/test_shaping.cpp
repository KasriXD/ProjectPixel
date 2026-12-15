#include "px/core/Utf8.hpp"
#include "px/fontbake/FontBaker.hpp"
#include "px/project/Font.hpp"
#include "px/project/OutlineFont.hpp"
#include "px/render/OutlineText.hpp"
#include "px/render/Text.hpp"
#include "px/text/Bidi.hpp"
#include "px/text/Shaper.hpp"
#include "px/text/Unicode.hpp"

// The syllable grammars are the shaper's own (not part of the module's interface).
#include "../engine/text/src/Syllables.hpp"

#include <doctest.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

// Joined letters and right-to-left text (docs/text.md#right-to-left-and-joined-letters).
using namespace px;

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in);
    std::ostringstream bytes;
    bytes << in.rdbuf();
    return bytes.str();
}

std::u32string u32(std::string_view s) {
    std::u32string out;
    for (std::size_t pos = 0; pos < s.size();)
        out.push_back(utf8::next(s, pos));
    return out;
}

// "latin" is Inter; any other name is Noto Sans of that script ("devanagari": NotoSansDevanagari).
std::string fontPath(std::string_view name) {
    if (name == "latin") return std::string(PX_SOURCE_DIR) + "/third_party/fonts/inter/Inter-Regular.ttf";
    std::string family(name);
    family[0] = static_cast<char>(family[0] - 'a' + 'A');
    return std::string(PX_SOURCE_DIR) + "/third_party/fonts/noto/NotoSans" + family + "-Regular.ttf";
}

// Fonts imported once (every character the font has), with each letter's number in the font itself.
// (A C string: GCC warns about a reference returned from a call given a temporary std::string.)
const fontbake::ImportedFont& imported(const char* name) {
    static std::map<std::string, std::unique_ptr<fontbake::ImportedFont>> fonts;
    auto& slot = fonts[std::string(name)];
    if (!slot) {
        const std::string ttf = readFile(fontPath(name));
        fontbake::ImportOptions options;
        options.ranges = {};
        auto r =
            fontbake::importFont(std::span(reinterpret_cast<const std::uint8_t*>(ttf.data()), ttf.size()), options);
        REQUIRE(r);
        // Through the file, as a game reads it.
        auto decoded = project::decodeOutlineFont(project::encodeOutlineFont(r->font), std::string(name) + ".pxfont");
        REQUIRE(decoded);
        r->font = std::move(*decoded);
        slot = std::make_unique<fontbake::ImportedFont>(std::move(*r));
    }
    return *slot;
}

// A run shaped as HarfBuzz prints it: [font letter=cluster@x,y+advance|...].
std::string shapedAsHarfBuzz(const fontbake::ImportedFont& f, const std::u32string& chars, bool rtl) {
    text::Script script = text::kScriptCommon;
    for (char32_t c : chars) {
        const text::Script s = text::script(c);
        if (s != text::kScriptCommon && s != text::kScriptInherited && s != text::kScriptUnknown) {
            script = s;
            break;
        }
    }
    const auto glyphs = text::shapeRun(f.font, chars, 0, chars.size(), rtl, script);
    std::string line = "[";
    for (std::size_t i = 0; i < glyphs.size(); ++i) {
        const text::ShapedGlyph& g = glyphs[i];
        if (i > 0) line += "|";
        line += std::format("{}={}", f.fontGlyphs[g.glyph], g.cluster);
        if (g.x != 0 || g.y != 0) line += std::format("@{},{}", g.x, g.y);
        line += std::format("+{}", g.advance);
    }
    return line + "]";
}

// tests/data/shaping/NAME.txt: texts shaped by HarfBuzz 8.3 (tools/text/make_shaping_cases.py).
void checkAgainstHarfBuzz(const std::string& name) {
    {
        CAPTURE(name);
        const fontbake::ImportedFont& f = imported(name.c_str());
        std::ifstream in(std::string(PX_TEST_DATA_DIR) + "/shaping/" + name + ".txt");
        REQUIRE(in.good());
        std::string line;
        int cases = 0, same = 0;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            const auto tab1 = line.find('\t');
            const auto tab2 = line.find('\t', tab1 + 1);
            std::u32string chars;
            std::istringstream hex(line.substr(0, tab1));
            std::string h;
            while (hex >> h)
                chars.push_back(static_cast<char32_t>(std::stoul(h, nullptr, 16)));
            const bool rtl = line.substr(tab1 + 1, tab2 - tab1 - 1) == "rtl";
            const std::string expected = line.substr(tab2 + 1);
            const std::string ours = shapedAsHarfBuzz(f, chars, rtl);
            ++cases;
            if (ours == expected) {
                ++same;
            } else {
                CHECK_MESSAGE(ours == expected, line.substr(0, tab1));
            }
        }
        MESSAGE(name << ": " << same << " of " << cases << " the same as HarfBuzz");
        CHECK(cases >= 390);
    }
}

} // namespace

TEST_CASE("Shaping matches HarfBuzz: Arabic, Hebrew and Latin texts") {
    // Hand-picked words and 400 random strings a script: joined letters, lam-alef, marks on
    // letters and on marks, joiners, kerning, ligatures, mirrored brackets.
    for (const char* name : {"arabic", "hebrew", "latin"})
        checkAgainstHarfBuzz(name);
}

TEST_CASE("Shaping matches HarfBuzz: Indic and South-East Asian texts") {
    // Hand-picked words and 400 random strings of each script's letters (more viramas and
    // joiners than in real text, so long syllables, broken ones and dotted circles happen):
    // the Indic shaper (nine scripts), the Universal Shaping Engine (Sinhala, Balinese),
    // Khmer, Myanmar, Thai and Lao.
    for (const char* name : {"devanagari", "bengali", "gurmukhi", "gujarati", "oriya", "tamil", "telugu", "kannada",
                             "malayalam", "sinhala", "khmer", "myanmar", "thai", "lao", "balinese"})
        checkAgainstHarfBuzz(name);
}

TEST_CASE("Shaping: Indic and Universal Shaping Engine categories and syllables") {
    using text::shapingCategories;
    // HarfBuzz's numbers: Indic C 1, H 4, M 7, Ra 15; positions PRE_M 2, BASE_C 4, BELOW_C 8, AFTER_SUB 9.
    CHECK(shapingCategories(0x0915).indic == 1); // KA
    CHECK(shapingCategories(0x0915).position == 4);
    CHECK(shapingCategories(0x094D).indic == 4);  // virama
    CHECK(shapingCategories(0x0930).indic == 15); // RA
    CHECK(shapingCategories(0x093F).indic == 7);  // vowel sign I: a matra drawn before the letter
    CHECK(shapingCategories(0x093F).position == 2);
    CHECK(shapingCategories(0x093E).position == 9);
    CHECK(shapingCategories(0x17D2).indic == 4);  // Khmer coeng
    CHECK(shapingCategories(0x17C1).indic == 22); // Khmer E: VPre
    CHECK(shapingCategories(0x103C).indic == 36); // Myanmar medial RA: MR
    CHECK(shapingCategories(0x0D9A).use == 1);    // Sinhala KA: USE base
    CHECK(shapingCategories(0x1B44).use == 12);   // Balinese adeg adeg: USE halant
    CHECK(shapingCategories(0x0041).indic == 0);  // not Indic: X
    CHECK(shapingCategories(0x0041).position == 14);

    // Vowels written as two that look like another vowel (DEVANAGARI A + AA = AA).
    const auto a = text::vowelConstraints(0x0905);
    CHECK(std::any_of(a.begin(), a.end(), [](const text::VowelConstraint& v) { return v.second == 0x093E; }));
    const auto ra = text::vowelConstraints(0x0930);
    REQUIRE(ra.size() == 1);
    CHECK(ra[0].second == 0x094D);
    CHECK(ra[0].third == 0x0907);
    CHECK(ra[0].kept == 1);
    CHECK(text::vowelConstraints(0x0915).empty());

    // Syllables: (serial << 4) | kind, kinds in the grammar's order (Indic: consonant 0, broken 4).
    const auto syllables = [](text::detail::Grammar g, std::vector<std::uint8_t> cats) {
        std::vector<std::uint8_t> out(cats.size());
        text::detail::findSyllables(g, cats, out);
        return out;
    };
    using text::detail::Grammar;
    // A matra with no letter (broken), then KA VIRAMA SSA I (one syllable: kshi), then KA.
    CHECK(syllables(Grammar::Indic, {7, 1, 4, 1, 7, 1}) ==
          std::vector<std::uint8_t>{0x14, 0x20, 0x20, 0x20, 0x20, 0x30});
    // Khmer: KA COENG RO E is one consonant syllable.
    CHECK(syllables(Grammar::Khmer, {1, 4, 15, 22}) == std::vector<std::uint8_t>{0x10, 0x10, 0x10, 0x10});
    // Myanmar: KA MEDIAL-RA E.
    CHECK(syllables(Grammar::Myanmar, {1, 36, 22}) == std::vector<std::uint8_t>{0x10, 0x10, 0x10});
    // USE: a lone vowel sign (broken, kind 7), then base, halant, base, vowel (one standard cluster, kind 2).
    CHECK(syllables(Grammar::Use, {35, 1, 12, 1, 35}) == std::vector<std::uint8_t>{0x17, 0x22, 0x22, 0x22, 0x22});
}

TEST_CASE("Shaping: Indic and South-East Asian letters move where they are drawn") {
    const auto shape = [](const char* name, std::string_view s) {
        const project::OutlineFont& font = imported(name).font;
        const std::u32string chars = u32(s);
        return text::shapeRun(font, chars, 0, chars.size(), false, text::script(chars[0]));
    };
    const auto glyphOf = [](const char* name, char32_t c) { return imported(name).font.glyphOf(c); };

    // कि: the I matra is written after KA but drawn before it; one cluster.
    const auto ki = shape("devanagari", "कि");
    REQUIRE(ki.size() == 2);
    CHECK(static_cast<int>(ki[1].glyph) == glyphOf("devanagari", U'क'));
    CHECK(static_cast<int>(ki[0].glyph) != glyphOf("devanagari", U'क'));
    CHECK(ki[0].cluster == 0);
    CHECK(ki[1].cluster == 0);
    // र्क: RA VIRAMA at the start becomes the reph, drawn after (above) KA.
    const auto rk = shape("devanagari", "र्क");
    REQUIRE(rk.size() == 2);
    CHECK(static_cast<int>(rk[0].glyph) == glyphOf("devanagari", U'क'));
    CHECK(static_cast<int>(rk[1].glyph) != glyphOf("devanagari", U'र'));
    // अा: a vowel and a vowel sign that would look like आ are shown apart, a dotted circle between.
    const auto aa = shape("devanagari", "\u0905\u093E");
    REQUIRE(aa.size() == 3);
    CHECK(static_cast<int>(aa[1].glyph) == glyphOf("devanagari", 0x25CC));
    // A lone vowel sign (a broken syllable) sits on a dotted circle too.
    const auto lone = shape("bengali", "\u09BF");
    REQUIRE(lone.size() == 2);
    CHECK(static_cast<int>(lone[1].glyph) == glyphOf("bengali", 0x25CC));

    // Khmer ក្រ: the coeng RO is drawn before KA.
    const auto kro = shape("khmer", "ក្រ");
    REQUIRE(kro.size() >= 2);
    CHECK(static_cast<int>(kro.back().glyph) == glyphOf("khmer", U'ក'));
    // Myanmar ကြ: the medial RA is drawn around (before) KA.
    const auto kra = shape("myanmar", "ကြ");
    REQUIRE(kra.size() == 2);
    CHECK(static_cast<int>(kra[1].glyph) == glyphOf("myanmar", U'က'));
    // HarfBuzz 8.3 looks at the next letter first in big rule sets, so a ZWJ between
    // keeps NYA's short form from being chosen; browsers show it so, and so does the engine.
    const auto nya = shape("myanmar", "ဉန");
    const auto nyaJoined = shape("myanmar", "ဉ\u200Dန");
    CHECK(static_cast<int>(nya[0].glyph) != glyphOf("myanmar", U'ဉ'));
    CHECK(static_cast<int>(nyaJoined[0].glyph) == glyphOf("myanmar", U'ဉ'));

    // Thai กำ: SARA AM is NIKHAHIT and SARA AA, one cluster with KO KAI.
    const auto kam = shape("thai", "กำ");
    REQUIRE(kam.size() == 3);
    CHECK(static_cast<int>(kam[0].glyph) == glyphOf("thai", U'ก'));
    CHECK(static_cast<int>(kam[2].glyph) == glyphOf("thai", 0x0E32));
    for (const auto& g : kam)
        CHECK(g.cluster == 0);

    // Sinhala ශ්‍රී (the Universal Shaping Engine): one cluster.
    const auto shri = shape("sinhala", "ශ්\u200Dරී");
    REQUIRE(!shri.empty());
    for (const auto& g : shri)
        CHECK(g.cluster == 0);

    // An old Thai font without Thai rules: a tone mark on a tall consonant (ป่) is
    // moved down and left by picking the font's private-use letter for it (HarfBuzz's way).
    project::OutlineFont old = imported("thai").font;
    old.shaping = {};
    old.serial = 0;
    const int moved = glyphOf("thai", U'ก');
    old.characters.push_back({0xF705, static_cast<project::GlyphId>(moved)});
    std::sort(
        old.characters.begin(), old.characters.end(),
        [](const project::CharacterGlyph& a, const project::CharacterGlyph& b) { return a.codepoint < b.codepoint; });
    const std::u32string poEk = u32("ป่");
    const auto shifted = text::shapeRun(old, poEk, 0, poEk.size(), false, text::script(poEk[0]));
    REQUIRE(shifted.size() == 2);
    CHECK(static_cast<int>(shifted[1].glyph) == moved);
    // With the font's own Thai rules the letter is left as it is.
    const auto kept = shape("thai", "ป่");
    REQUIRE(kept.size() == 2);
    CHECK(static_cast<int>(kept[1].glyph) != moved);
}

TEST_CASE("Shaping: a font imported with only its writing system's characters shapes the same") {
    const auto& sets = fontbake::characterSets();
    const auto findSet = [&](std::string_view start) {
        const auto it = std::find_if(sets.begin(), sets.end(), [&](const fontbake::CharacterSet& s) {
            return std::string_view(s.name).starts_with(start);
        });
        REQUIRE(it != sets.end());
        return static_cast<std::size_t>(it - sets.begin());
    };
    const struct {
        const char* font;
        const char* set;
        const char* text;
    } cases[] = {{"devanagari", "Devanagari", "क्षत्रिय र्कि"},
                 {"tamil", "Tamil", "ஸ்ரீ கொ"},
                 {"thai", "Thai", "กำ ป่"},
                 {"khmer", "Khmer", "ក្រុម"},
                 {"myanmar", "Myanmar", "ကြွ"}};
    for (const auto& c : cases) {
        CAPTURE(c.font);
        const std::string ttf = readFile(fontPath(c.font));
        const std::span bytes(reinterpret_cast<const std::uint8_t*>(ttf.data()), ttf.size());
        // Studio would tick this set (the font has a good part of it) and not, say, Arabic.
        const auto counts = fontbake::charactersInSets(bytes);
        REQUIRE(counts);
        const std::size_t i = findSet(c.set);
        CHECK(sets[i].needsRules);
        CHECK((*counts)[i] > 40);
        CHECK((*counts)[findSet("Arabic")] == 0);
        fontbake::ImportOptions options;
        options.ranges = sets[i].ranges;
        auto part = fontbake::importFont(bytes, options);
        REQUIRE(part);
        CHECK(part->font.glyphs.size() < imported(c.font).font.glyphs.size());
        // The same letters of the font, in the same places (letters reached only by the rules are kept).
        const std::u32string chars = u32(c.text);
        const auto all = text::shapeRun(imported(c.font).font, chars, 0, chars.size(), false, text::script(chars[0]));
        const auto some = text::shapeRun(part->font, chars, 0, chars.size(), false, text::script(chars[0]));
        REQUIRE(all.size() == some.size());
        for (std::size_t k = 0; k < all.size(); ++k) {
            CHECK(imported(c.font).fontGlyphs[all[k].glyph] == part->fontGlyphs[some[k].glyph]);
            CHECK(all[k].cluster == some[k].cluster);
            CHECK(all[k].advance == some[k].advance);
            CHECK(all[k].x == some[k].x);
            CHECK(all[k].y == some[k].y);
        }
    }
}

TEST_CASE("Shaping: Arabic letters join, a font's rules make lam-alef, marks sit on their letters") {
    const fontbake::ImportedFont& f = imported("arabic");
    const project::OutlineFont& font = f.font;
    CHECK(font.ruleCount() > 20);
    CHECK(font.glyphs[0].codepoint == 0); // the font's own empty letter stays letter 0
    // Noto Sans Arabic draws a letter as its body and its dots (letters with no advance).
    const auto bodies = [](const std::vector<text::ShapedGlyph>& glyphs) {
        std::vector<text::ShapedGlyph> out;
        for (const auto& g : glyphs)
            if (g.advance > 0) out.push_back(g);
        return out;
    };
    // ب alone, then three of them joined: initial, medial, final forms are other letters.
    const auto alone = bodies(text::shapeRun(font, u32("ب"), 0, 1, true, text::script(U'ب')));
    const auto three = bodies(text::shapeRun(font, u32("ببب"), 0, 3, true, text::script(U'ب')));
    REQUIRE(alone.size() == 1);
    REQUIRE(three.size() == 3);
    // Shown right to left: the last character (final form) comes first.
    CHECK(three[0].cluster == 2);
    CHECK(three[2].cluster == 0);
    CHECK(three[0].glyph != three[1].glyph);
    CHECK(three[1].glyph != three[2].glyph);
    for (const auto& g : three)
        CHECK(g.glyph != alone[0].glyph);
    // A mark (fatha) goes over its letter: no advance of its own, moved onto it.
    const auto marked = text::shapeRun(font, u32("بَ"), 0, 2, true, text::script(U'ب'));
    REQUIRE(marked.size() == 3); // fatha, dot, body
    CHECK(marked[0].advance == 0);
    CHECK((marked[0].x != 0 || marked[0].y != 0));
    CHECK(marked[0].cluster == 0); // one cluster with its letter
    // Without the font's rules: the letters as their characters name them; the engine's own
    // joined forms (Unicode's presentation forms) when the font has them.
    fontbake::ImportOptions plain;
    plain.ranges = {};
    plain.shaping = false;
    const std::string ttf = readFile(fontPath("arabic"));
    auto noRules =
        fontbake::importFont(std::span(reinterpret_cast<const std::uint8_t*>(ttf.data()), ttf.size()), plain);
    REQUIRE(noRules);
    CHECK(noRules->font.ruleCount() == 0);
    // Lam and alef become one letter (Unicode's presentation form, which the font has).
    const auto lamAlef = text::shapeRun(noRules->font, u32("لا"), 0, 2, true, text::script(U'ل'));
    REQUIRE(lamAlef.size() == 1);
    CHECK(lamAlef[0].glyph == noRules->font.glyphOf(0xFEFB));
    const auto unjoined = text::shapeRun(noRules->font, u32("ببب"), 0, 3, true, text::script(U'ب'));
    REQUIRE(unjoined.size() == 3);
    if (noRules->font.glyphOf(0xFE91) >= 0) {
        CHECK(unjoined[2].glyph == noRules->font.glyphOf(0xFE91)); // initial beh
        CHECK(unjoined[1].glyph == noRules->font.glyphOf(0xFE92)); // medial
        CHECK(unjoined[0].glyph == noRules->font.glyphOf(0xFE90)); // final
    }
}

TEST_CASE("Shaping: paragraphs in both directions, clusters to break lines at, remembered") {
    const fontbake::ImportedFont& f = imported("arabic");
    // "abc" and an Arabic word: left to right overall, the Arabic word shown right to left.
    const auto mixed = text::shapeParagraph(f.font, u32("ab سلام cd"));
    CHECK(mixed->level == 0);
    REQUIRE(!mixed->clusters.empty());
    std::size_t glyphs = 0;
    for (const text::ShapedCluster& c : mixed->clusters) {
        CHECK(c.start < c.end);
        glyphs += c.glyphCount;
    }
    CHECK(glyphs == mixed->glyphs.size());
    // Clusters are in reading order and cover the text once.
    std::uint32_t next = 0;
    for (const text::ShapedCluster& c : mixed->clusters) {
        CHECK(c.start == next);
        next = c.end;
    }
    CHECK(next == u32("ab سلام cd").size());
    CHECK(mixed->clusters[2].space);
    CHECK((mixed->clusters[3].level & 1) == 1); // the Arabic word
    // An Arabic paragraph reads right to left; forcing a direction overrides it.
    CHECK(text::shapeParagraph(f.font, u32("سلام abc"))->level == 1);
    CHECK(text::shapeParagraph(f.font, u32("سلام"), text::Direction::LeftToRight)->level == 0);
    // Remembered: the same paragraph is the same result (a font read from a file has a serial).
    REQUIRE(f.font.serial != 0);
    CHECK(text::shapeParagraph(f.font, u32("ab سلام cd")) == mixed);
    project::OutlineFont copy = f.font;
    copy.serial = 0; // made in code: shaped each time
    CHECK(text::shapeParagraph(copy, u32("ab سلام cd")) != text::shapeParagraph(copy, u32("ab سلام cd")));
    CHECK(text::shapeParagraph(copy, u32(""))->glyphs.empty());
}

TEST_CASE("Shaping: scripts of characters, and tags") {
    const auto s = text::resolveScripts(u32("1 سلام, hi!"));
    CHECK(s[0] == text::script(U'س')); // leading digits take the first script found
    CHECK(s[5] == text::script(U'س'));
    CHECK(s[6] == text::script(U'س')); // the comma after the Arabic word
    CHECK(s[8] == text::script(U'h'));
    CHECK(s[10] == text::script(U'h'));
    CHECK(project::tagName(text::scriptTag(text::script(U'ب'))) == "arab");
    CHECK(project::tagName(text::scriptTag(text::script(U'א'))) == "hebr");
    CHECK(project::tagName(text::scriptTag(text::script(U'a'))) == "latn");
    CHECK(text::scriptTag(text::kScriptCommon) == 0);
    CHECK(text::rightToLeftScript(text::script(U'ب')));
    CHECK_FALSE(text::rightToLeftScript(text::script(U'a')));
}

TEST_CASE("Shaping: hostile fonts and texts never crash and stay bounded") {
    // Random damage to a real font's rules (the decoder refuses most; what it lets through is
    // shaped without crashing), and long texts of random characters through every font.
    const fontbake::ImportedFont& f = imported("arabic");
    const std::vector<std::uint8_t> file = project::encodeOutlineFont(f.font);
    std::mt19937 random(4747);
    int decoded = 0;
    for (int round = 0; round < 300; ++round) {
        std::vector<std::uint8_t> damaged = file;
        for (int i = 0; i < 4; ++i)
            damaged[random() % damaged.size()] = static_cast<std::uint8_t>(random());
        auto font = project::decodeOutlineFont(damaged, "damaged.pxfont");
        if (!font) continue;
        ++decoded;
        font->serial = 0;
        (void)text::shapeParagraph(*font, u32("لا سلام بِسْمِ (اللَّهِ) abc"));
    }
    MESSAGE("damaged fonts that still decoded: " << decoded);
    // Rules that call each other in circles, and ligatures and forms swapped at random: the
    // limits (16 rules deep, a budget of steps, a longest text) stop them.
    for (int round = 0; round < 60; ++round) {
        project::OutlineFont font = f.font;
        font.serial = 0;
        const auto glyphCount = static_cast<std::uint32_t>(font.glyphs.size());
        for (auto* table : {&font.shaping.substitutions, &font.shaping.positions}) {
            const auto lookups = static_cast<std::uint32_t>(table->size());
            for (project::Lookup& l : *table) {
                for (project::Subtable& s : l.subtables) {
                    for (project::ContextRule& r : s.rules)
                        for (project::NestedLookup& n : r.lookups)
                            if (random() % 2 == 0) n.lookup = static_cast<std::uint16_t>(random() % lookups);
                    for (auto& [from, to] : s.singles)
                        if (random() % 4 == 0) to = static_cast<project::GlyphId>(random() % glyphCount);
                    for (auto& [from, to] : s.sequences)
                        if (random() % 4 == 0) to.assign(1 + random() % 8, static_cast<project::GlyphId>(from));
                }
            }
        }
        auto again = project::decodeOutlineFont(project::encodeOutlineFont(font), "circles.pxfont");
        if (!again) continue;
        again->serial = 0;
        const auto shaped = text::shapeParagraph(*again, u32("لا سلام بِسْمِ (اللَّهِ) abc ببببببببب"));
        CHECK(shaped->glyphs.size() <= 512);
    }
    std::vector<char32_t> pool;
    for (char32_t c = 0x600; c < 0x700; ++c)
        pool.push_back(c);
    for (char32_t c : u32(" ()[]abc123‌‍‫‬⁧⁩́◌"))
        pool.push_back(c);
    for (const std::string name : {"arabic", "hebrew", "latin"}) {
        const fontbake::ImportedFont& font = imported(name.c_str());
        for (int round = 0; round < 20; ++round) {
            std::u32string t;
            for (int i = 0; i < 2000; ++i)
                t.push_back(pool[random() % pool.size()]);
            const auto shaped = text::shapeParagraph(font.font, t);
            CHECK(shaped->glyphs.size() <= t.size() * 8 + 256);
        }
    }
}

TEST_CASE("Text layout: right to left with a bitmap font, mirrored brackets, lines kept in order") {
    // A bitmap font with a letter for each of a b c ( ) א ב and space, 10 pixels wide.
    project::FontData font;
    font.size = 10;
    font.lineHeight = 12;
    font.ascent = 10;
    float x = 0.0f;
    for (char32_t c : u32(" abc()אב?")) {
        project::Glyph g;
        g.codepoint = c;
        g.advance = 10.0f;
        g.source = {x, 0.0f, 8.0f, 10.0f};
        x += 10.0f;
        font.glyphs.push_back(g);
    }
    std::sort(font.glyphs.begin(), font.glyphs.end(), [](auto& a, auto& b) { return a.codepoint < b.codepoint; });
    const auto sourceOf = [&](char32_t c) { return font.find(c)->source.x; };
    // "אב" is shown as בא: the first character on the right.
    render::TextLayout l = render::layoutText(font, "אב");
    REQUIRE(l.glyphs.size() == 2);
    CHECK(l.glyphs[0].source.x == sourceOf(U'ב'));
    CHECK(l.glyphs[1].source.x == sourceOf(U'א'));
    // Brackets in right-to-left text are mirrored: "(א)" shows as "(א)" read right to left.
    l = render::layoutText(font, "(א)");
    REQUIRE(l.glyphs.size() == 3);
    CHECK(l.glyphs[0].source.x == sourceOf(U'('));
    CHECK(l.glyphs[2].source.x == sourceOf(U')'));
    // Left-to-right text is laid out as before.
    l = render::layoutText(font, "ab");
    CHECK(l.glyphs[0].source.x == sourceOf(U'a'));
    CHECK(l.glyphs[0].dest.x == 0.0f);
    // Forced right to left: "ab" in a right-to-left paragraph keeps its own order.
    render::TextLayoutOptions rtl;
    rtl.direction = text::Direction::RightToLeft;
    l = render::layoutText(font, "ab", rtl);
    CHECK(l.glyphs[0].source.x == sourceOf(U'a'));
    // Wrapping: each line keeps the words in reading order, right to left.
    rtl.wrapWidth = 25.0f;
    l = render::layoutText(font, "אב בא", rtl);
    CHECK(l.lines == 2);
    REQUIRE(l.glyphs.size() == 4);
    CHECK(l.glyphs[0].dest.y == l.glyphs[1].dest.y);
    CHECK(l.glyphs[2].dest.y > l.glyphs[0].dest.y);
    CHECK(l.glyphs[0].source.x == sourceOf(U'ב')); // first line: אב shown as בא
    CHECK(render::directionOf("rtl") == text::Direction::RightToLeft);
    CHECK(render::directionOf("ltr") == text::Direction::LeftToRight);
    CHECK(render::directionOf("auto") == text::Direction::Auto);
}

TEST_CASE("Text layout: an outline font's joined forms, in the atlas and on screen") {
    const fontbake::ImportedFont& f = imported("arabic");
    render::OutlineAtlas atlas(f.font, 32, 1);
    CHECK(atlas.add("سلام"));
    // The atlas holds the forms shaping chose, not the characters' own letters.
    const auto shaped = text::shapeParagraph(f.font, u32("سلام"));
    for (const text::ShapedGlyph& g : shaped->glyphs)
        CHECK(atlas.data().find(g.glyph) != nullptr);
    CHECK_FALSE(atlas.add("سلام")); // nothing new
    const render::TextLayout l = render::layoutText(atlas.data(), "سلام");
    CHECK(l.glyphs.size() == shaped->glyphs.size());
    // Shown right to left: the first character's letter is the rightmost.
    float right = -1.0f;
    for (const render::PlacedGlyph& g : l.glyphs)
        right = std::max(right, g.dest.x);
    CHECK(l.glyphs.back().dest.x == right);
    // Right-aligned and wrapped: two lines, each right to left.
    render::TextLayoutOptions o;
    o.wrapWidth = 50.0f;
    atlas.add("سلام عليكم سلام");
    const render::TextLayout wrapped = render::layoutText(atlas.data(), "سلام عليكم سلام", o);
    CHECK(wrapped.lines >= 2);
    // Pixel art: whole pixels for every letter.
    project::OutlineFont pixelArt = f.font;
    pixelArt.smooth = false;
    render::OutlineAtlas pixels(pixelArt, 16, 1);
    pixels.add("بِسْمِ");
    for (const render::PlacedGlyph& g : render::layoutText(pixels.data(), "بِسْمِ").glyphs) {
        CHECK(g.dest.x == std::round(g.dest.x));
        CHECK(g.dest.y == std::round(g.dest.y));
    }
}

TEST_CASE("Outline fonts with rules: the file round-trips and every cut is refused") {
    // Hebrew letters and points: marks on letters, mark classes, kerning, rules in contexts.
    const std::string ttf = readFile(fontPath("hebrew"));
    fontbake::ImportOptions options;
    options.ranges = {{0x5B0, 0x5EA}, {0x20, 0x20}};
    auto r = fontbake::importFont(std::span(reinterpret_cast<const std::uint8_t*>(ttf.data()), ttf.size()), options);
    REQUIRE(r);
    CHECK(r->font.ruleCount() > 0);
    const std::vector<std::uint8_t> file = project::encodeOutlineFont(r->font);
    MESSAGE("Hebrew letters and points: " << file.size() << " bytes, " << r->font.ruleCount() << " rules");
    auto back = project::decodeOutlineFont(file, "hebrew.pxfont");
    REQUIRE(back);
    CHECK(project::encodeOutlineFont(*back) == file);
    CHECK(back->characters.size() == r->font.characters.size());
    CHECK(back->glyphs.size() == r->font.glyphs.size());
    for (std::size_t n = 0; n < file.size(); n += 1 + n / 2048) {
        REQUIRE_FALSE(project::decodeOutlineFont(std::span(file.data(), n), "cut.pxfont"));
    }
    // A version 1 file (Milestone 47a's), made byte by byte: letters by character, kerning
    // pairs between characters. Its kerning becomes a rule, its letters are mapped.
    std::vector<std::uint8_t> v1;
    const auto u8 = [&](unsigned v) { v1.push_back(static_cast<std::uint8_t>(v)); };
    const auto u16 = [&](unsigned v) { u8(v & 0xFF), u8(v >> 8); };
    const auto u32v = [&](unsigned v) { u16(v & 0xFFFF), u16(v >> 16); };
    for (char c : std::string("PXOF"))
        u8(static_cast<unsigned char>(c));
    u16(1);                           // version
    u16(16), u16(12), u16(4), u16(0); // units per em, ascent, descent, line gap
    u8(1), u8(128), u16(16);          // smooth, threshold, size
    u32v(2), u32v(1), u32v(0);        // letters, kerning pairs, source
    for (char32_t c : {U'O', U'V'}) {
        u32v(c);
        u16(12); // advance
        u16(0), u16(0), u16(10), u16(10);
        u16(0); // no outline
    }
    u32v(U'O'), u32v(U'V'), u16(static_cast<unsigned>(-2) & 0xFFFF);
    const auto old = project::decodeOutlineFont(v1, "v1.pxfont");
    REQUIRE(old);
    CHECK(old->glyphOf(U'O') == 0);
    CHECK(old->glyphOf(U'V') == 1);
    CHECK(old->kerningPairs() == 1);
    const auto ov = text::shapeRun(*old, u32("OV"), 0, 2, false, text::script(U'O'));
    REQUIRE(ov.size() == 2);
    CHECK(ov[0].advance == 10); // 12 - 2
    for (std::size_t n = 0; n < v1.size(); ++n)
        REQUIRE_FALSE(project::decodeOutlineFont(std::span(v1.data(), n), "cut.pxfont"));
}
