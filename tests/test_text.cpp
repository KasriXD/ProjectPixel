#include "px/core/Utf8.hpp"
#include "px/text/Bidi.hpp"
#include "px/text/LineBreak.hpp"
#include "px/text/Unicode.hpp"

#include <doctest.h>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace px;
using namespace px::text;

namespace {

std::vector<char32_t> chars(std::string_view s) {
    std::vector<char32_t> out;
    std::size_t pos = 0;
    while (pos < s.size())
        out.push_back(utf8::next(s, pos));
    return out;
}

std::vector<std::string> split(const std::string& s, char by) {
    std::vector<std::string> out;
    std::string part;
    std::istringstream in(s);
    while (std::getline(in, part, by))
        out.push_back(part);
    return out;
}

// Runs Unicode's BidiCharacterTest lines in `path`: the levels and the order
// of every case. Returns the number of cases checked.
int runBidiCharacterTest(const std::string& path) {
    std::ifstream in(path);
    REQUIRE(in.good());
    std::string line;
    int cases = 0;
    int failures = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        const auto fields = split(line, ';');
        REQUIRE(fields.size() == 5);
        std::vector<char32_t> text;
        for (const auto& hex : split(fields[0], ' ')) {
            if (!hex.empty()) text.push_back(static_cast<char32_t>(std::stoul(hex, nullptr, 16)));
        }
        const int dir = std::stoi(fields[1]);
        const Direction direction =
            dir == 0 ? Direction::LeftToRight : (dir == 1 ? Direction::RightToLeft : Direction::Auto);
        const int paragraphLevel = std::stoi(fields[2]);
        const auto expected = split(fields[3], ' ');
        BidiParagraph p = resolveBidi(text, direction);
        applyLineLevels(text, p.levels, p.level);
        bool ok = p.level == paragraphLevel && expected.size() == text.size();
        std::vector<std::uint8_t> kept;
        std::vector<int> keptIndex;
        for (std::size_t i = 0; ok && i < text.size(); ++i) {
            if (expected[i] == "x") continue;
            if (std::stoi(expected[i]) != p.levels[i]) ok = false;
            kept.push_back(p.levels[i]);
            keptIndex.push_back(static_cast<int>(i));
        }
        if (ok) {
            // The order, without the characters the algorithm removes.
            const auto order = visualOrder(kept);
            std::string got;
            for (int k : order)
                got += (got.empty() ? "" : " ") + std::to_string(keptIndex[static_cast<std::size_t>(k)]);
            if (got != fields[4]) ok = false;
        }
        if (!ok && ++failures <= 5) {
            std::string levels;
            for (auto l : p.levels)
                levels += std::to_string(l) + " ";
            MESSAGE("failed: " << line << " got level " << p.level << " levels " << levels);
        }
        ++cases;
    }
    CHECK(failures == 0);
    return cases;
}

// Runs Unicode's BidiTest (cases written as bidirectional classes, each
// given as one character of that class). Returns the number of cases.
int runBidiTest(const std::string& path) {
    static const std::vector<std::pair<std::string, char32_t>> kExample{
        {"L", U'a'},     {"R", 0x05D0},   {"AL", 0x0627},  {"EN", U'1'},    {"ES", U'+'},    {"ET", U'%'},
        {"AN", 0x0661},  {"CS", U','},    {"NSM", 0x0300}, {"BN", 0x00AD},  {"B", 0x2029},   {"S", U'\t'},
        {"WS", U' '},    {"ON", U'!'},    {"LRE", 0x202A}, {"LRO", 0x202D}, {"RLE", 0x202B}, {"RLO", 0x202E},
        {"PDF", 0x202C}, {"LRI", 0x2066}, {"RLI", 0x2067}, {"FSI", 0x2068}, {"PDI", 0x2069}};
    std::ifstream in(path);
    REQUIRE(in.good());
    std::string line;
    std::vector<std::string> levels;
    std::string reorder;
    int cases = 0;
    int failures = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        const auto trim = [](std::string s) {
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
                s.pop_back();
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
                s.erase(s.begin());
            return s;
        };
        if (line.starts_with("@Levels:")) {
            levels.clear();
            for (const auto& l : split(trim(line.substr(8)), ' '))
                if (!l.empty()) levels.push_back(l);
            continue;
        }
        if (line.starts_with("@Reorder:")) {
            reorder.clear();
            for (const auto& l : split(trim(line.substr(9)), ' '))
                if (!l.empty()) reorder += (reorder.empty() ? "" : " ") + l;
            continue;
        }
        const auto fields = split(line, ';');
        REQUIRE(fields.size() == 2);
        std::vector<char32_t> text;
        for (const auto& name : split(trim(fields[0]), ' ')) {
            if (name.empty()) continue;
            for (const auto& [n, c] : kExample)
                if (n == name) text.push_back(c);
        }
        const int bits = std::stoi(trim(fields[1]));
        for (int bit = 0; bit < 3; ++bit) {
            if ((bits & (1 << bit)) == 0) continue;
            const Direction direction =
                bit == 0 ? Direction::Auto : (bit == 1 ? Direction::LeftToRight : Direction::RightToLeft);
            BidiParagraph p = resolveBidi(text, direction);
            applyLineLevels(text, p.levels, p.level);
            bool ok = levels.size() == text.size();
            std::vector<std::uint8_t> kept;
            std::vector<int> keptIndex;
            for (std::size_t i = 0; ok && i < text.size(); ++i) {
                if (levels[i] == "x") continue;
                if (std::stoi(levels[i]) != p.levels[i]) ok = false;
                kept.push_back(p.levels[i]);
                keptIndex.push_back(static_cast<int>(i));
            }
            if (ok) {
                std::string got;
                for (int k : visualOrder(kept))
                    got += (got.empty() ? "" : " ") + std::to_string(keptIndex[static_cast<std::size_t>(k)]);
                if (got != reorder) ok = false;
            }
            if (!ok && ++failures <= 5) MESSAGE("failed: " << line << " (direction " << bit << ")");
            ++cases;
        }
    }
    CHECK(failures == 0);
    return cases;
}

} // namespace

TEST_CASE("Unicode properties of characters") {
    CHECK(bidiClass(U'a') == BidiClass::L);
    CHECK(bidiClass(U'א') == BidiClass::R);  // Hebrew alef
    CHECK(bidiClass(U'ا') == BidiClass::AL); // Arabic alef
    CHECK(bidiClass(U'1') == BidiClass::EN);
    CHECK(bidiClass(U'١') == BidiClass::AN); // Arabic-Indic one
    CHECK(bidiClass(U' ') == BidiClass::WS);
    CHECK(bidiClass(U'́') == BidiClass::NSM);
    CHECK(bidiClass(char32_t{0x2067}) == BidiClass::RLI);
    CHECK(bidiClass(U'\U000E0001') == BidiClass::BN);
    CHECK(bidiClass(U'׫') == BidiClass::R); // unassigned in the Hebrew block: right to left
    CHECK(joining(U'ب') == Joining::Dual);   // beh
    CHECK(joining(U'ا') == Joining::Right);  // alef
    CHECK(joining(U'ـ') == Joining::Causing);
    CHECK(joining(U'َ') == Joining::Transparent);
    CHECK(joining(U'a') == Joining::None);
    CHECK(scriptCode(script(U'ا')) == "Arab");
    CHECK(scriptCode(script(U'א')) == "Hebr");
    CHECK(scriptCode(script(U'a')) == "Latn");
    CHECK(script(U' ') == kScriptCommon);
    CHECK(script(U'́') == kScriptInherited);
    CHECK(scriptByCode("Arab") == script(U'ب'));
    CHECK(combiningClass(U'́') == 230);
    CHECK(combiningClass(U'ّ') == 33); // shadda
    CHECK(combiningClass(U'a') == 0);
    CHECK(mirror(U'(') == U')');
    CHECK(mirror(U'«') == U'»');
    CHECK(mirror(U'a') == 0);
    char32_t pair = 0;
    CHECK(bracket(U'[', &pair) == Bracket::Opening);
    CHECK(pair == U']');
    CHECK(bracket(U'}', &pair) == Bracket::Closing);
    CHECK(bracket(U'<') == Bracket::None);
    CHECK(drawsNothing(U'‍'));
    CHECK(drawsNothing(U'‏'));
    CHECK_FALSE(drawsNothing(U'a'));
    CHECK(isMark(U'ً'));
    CHECK(category(U'A') == Category::Lu);
    CHECK(unicodeVersion() == "15.1.0");
    CHECK(category(U'\U0010FFFF') == Category::Cn);
}

TEST_CASE("Right-to-left text in the order a reader expects") {
    // "abc ABC" where ABC is Hebrew: shown as abc CBA.
    const auto text = chars("abc אבג");
    BidiParagraph p = resolveBidi(text);
    CHECK(p.level == 0);
    CHECK(p.levels == std::vector<std::uint8_t>{0, 0, 0, 0, 1, 1, 1});
    CHECK(visualOrder(p.levels) == std::vector<int>{0, 1, 2, 3, 6, 5, 4});
    // A Hebrew paragraph with a number: the number stays left to right.
    const auto hebrew = chars("א 123 ב");
    p = resolveBidi(hebrew);
    CHECK(p.level == 1);
    CHECK(visualOrder(p.levels) == std::vector<int>{6, 5, 2, 3, 4, 1, 0});
    // Forcing a direction.
    p = resolveBidi(chars("abc"), Direction::RightToLeft);
    CHECK(p.level == 1);
    CHECK(p.levels == std::vector<std::uint8_t>{2, 2, 2});
    CHECK(needsBidi(chars("א")));
    CHECK_FALSE(needsBidi(chars("Hello, world 123!")));
    CHECK(resolveBidi({}).levels.empty());
    // Too many embeddings: the levels stop at 125.
    std::vector<char32_t> deep(300, char32_t{0x202B});
    deep.push_back(U'a');
    p = resolveBidi(deep);
    CHECK(p.levels.back() <= 126);
}

TEST_CASE("Unicode's own bidirectional test cases") {
    // Samples of Unicode's BidiCharacterTest and BidiTest. The whole files are
    // checked when PX_BIDI_CHARACTER_TEST and PX_BIDI_TEST name them.
    const int cases = runBidiCharacterTest(std::string(PX_TEST_DATA_DIR) + "/unicode/BidiCharacterTest-sample.txt");
    CHECK(cases > 2000);
    if (const char* all = std::getenv("PX_BIDI_CHARACTER_TEST")) MESSAGE("all cases: " << runBidiCharacterTest(all));
    const int classCases = runBidiTest(std::string(PX_TEST_DATA_DIR) + "/unicode/BidiTest-sample.txt");
    CHECK(classCases > 2000);
    if (const char* all = std::getenv("PX_BIDI_TEST")) MESSAGE("all class cases: " << runBidiTest(all));
}

namespace {

// Runs Unicode's LineBreakTest lines in `path` ("× 0041 ÷ 0020 ..."): where
// a line may break between every pair. Returns the number of cases (each
// failure is reported).
int runLineBreakTest(const std::string& path) {
    std::ifstream in(path);
    REQUIRE(in.good());
    std::string line;
    int cases = 0;
    int failures = 0;
    while (std::getline(in, line)) {
        line = line.substr(0, line.find('#'));
        if (line.find_first_not_of(" \t") == std::string::npos) continue;
        std::vector<char32_t> text;
        std::vector<bool> expected; // a break before each character after the first
        std::istringstream words(line);
        std::string w;
        bool breakNext = false;
        while (words >> w) {
            if (w == "\xC3\xB7") { // ÷
                breakNext = true;
            } else if (w == "\xC3\x97") { // ×
                breakNext = false;
            } else {
                if (!text.empty()) expected.push_back(breakNext);
                text.push_back(static_cast<char32_t>(std::stoul(w, nullptr, 16)));
            }
        }
        ++cases;
        const std::vector<Break> got = lineBreaks(text);
        bool ok = got.size() == text.size();
        for (std::size_t i = 1; ok && i < text.size(); ++i)
            ok = (got[i] != Break::None) == expected[i - 1];
        if (!ok && ++failures <= 10) {
            std::string seen;
            for (std::size_t i = 1; i < got.size(); ++i)
                seen += got[i] == Break::None ? "x " : "/ ";
            MESSAGE("failed: " << line << " got " << seen);
        }
    }
    CHECK(failures == 0);
    return cases;
}

std::vector<std::size_t> breaksIn(std::string_view s) {
    const auto text = chars(s);
    const auto b = lineBreaks(text);
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < b.size(); ++i)
        if (b[i] != Break::None) out.push_back(i);
    return out;
}

} // namespace

TEST_CASE("Line breaking: Unicode's own test cases, and where Chinese, Japanese and Korean lines break") {
    // A sample of Unicode's LineBreakTest (15.1); the whole file is checked
    // when PX_LINE_BREAK_TEST names it (third_party/unicode/README.md).
    CHECK(runLineBreakTest(std::string(PX_TEST_DATA_DIR) + "/unicode/LineBreakTest-sample.txt") > 1000);
    if (const char* all = std::getenv("PX_LINE_BREAK_TEST")) MESSAGE("all cases: " << runLineBreakTest(all));

    // English: after spaces and hyphens; numbers stay whole.
    CHECK(breaksIn("a well-known $1.50 fee") == std::vector<std::size_t>{2, 7, 13, 19});
    // Chinese: between any two characters, but not before 。 or ， and not after 「.
    CHECK(breaksIn("你好，世界。") == std::vector<std::size_t>{1, 3, 4});
    CHECK(breaksIn("他说「好」") == std::vector<std::size_t>{1, 2});
    // Japanese: small kana and the long vowel mark do not start a line.
    CHECK(breaksIn("ちょっとコーヒー") == std::vector<std::size_t>{3, 4, 6});
    // Korean: at spaces (between syllables too, as UAX #14 says by default).
    CHECK(breaksIn("안녕 세계").front() == 1);
    // A line separator ends the line; marks stay with their letters.
    const auto sep = lineBreaks(chars("a\u2028b"));
    CHECK(sep[2] == Break::Mandatory);
    CHECK(breaksIn("e\u0301 f") == std::vector<std::size_t>{3});
    CHECK(lineBreaks(std::span<const char32_t>{}).empty());
}
