// The shader language (docs/shaders.md, ADR 0068): compiling, the problems a
// creator is told about, and the shader machine on the processor.
#include "px/shading/Shader.hpp"

#include <doctest.h>

#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

using namespace px::shading;

namespace {

// A small picture: w x h pixels of one colour, with `opaque` pixels set.
struct TestPicture {
    int w = 0;
    int h = 0;
    std::vector<std::uint8_t> rgba;
    TestPicture(int width, int height, std::array<std::uint8_t, 4> fill)
        : w(width), h(height), rgba(static_cast<std::size_t>(width * height) * 4u) {
        for (std::size_t i = 0; i < rgba.size(); ++i)
            rgba[i] = fill[i % 4];
    }
    void set(int x, int y, std::array<std::uint8_t, 4> c) {
        std::copy(c.begin(), c.end(), rgba.begin() + (y * w + x) * 4);
    }
    [[nodiscard]] Picture picture() const { return {rgba.data(), w, h}; }
};

std::array<int, 4> pixelAt(const std::vector<std::uint8_t>& out, int width, int x, int y) {
    const std::size_t at =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
    return {out[at], out[at + 1], out[at + 2], out[at + 3]};
}

Program mustCompile(std::string_view source) {
    CompileResult r = compile(source);
    INFO(r.error.describe());
    REQUIRE(r.ok());
    return *r.program;
}

std::string problem(std::string_view source) {
    const CompileResult r = compile(source);
    REQUIRE_FALSE(r.ok());
    return r.error.describe();
}

std::vector<std::uint8_t> run(const Program& p, const TestPicture& pic, BakeSettings settings = {}) {
    if (settings.frame.w == 0) settings.frame = {0, 0, pic.w, pic.h};
    if (settings.params == std::array<float, kParamFloats>{}) settings.params = paramValues(p, {});
    std::vector<std::uint8_t> out;
    bake(p, pic.picture(), settings, out);
    return out;
}

} // namespace

TEST_CASE("Shaders: the plain shader changes nothing") {
    TestPicture pic(3, 2, {10, 20, 30, 255});
    pic.set(1, 1, {200, 100, 50, 128});
    const Program& plain = plainProgram();
    CHECK(plain.code.empty());
    CHECK(plain.margin == 0);
    const auto out = run(plain, pic);
    CHECK(out == pic.rgba);
}

TEST_CASE("Shaders: a flash, a param and its settings") {
    const Program p = mustCompile(R"(
-- Makes the sprite flash.
param amount = 1 from 0 to 1
param flash = #ffffff
color.rgb = mix(color.rgb, flash.rgb, amount)
)");
    REQUIRE(p.params.size() == 2);
    CHECK(p.params[0].name == "amount");
    CHECK(p.params[0].ranged);
    CHECK(p.params[0].to == 1.0f);
    CHECK(p.params[1].width == 4);
    CHECK_FALSE(p.usesTime);
    TestPicture pic(2, 1, {40, 80, 120, 255});
    pic.set(1, 0, {0, 0, 0, 0});
    auto out = run(p, pic);
    CHECK(pixelAt(out, 2, 0, 0) == std::array<int, 4>{255, 255, 255, 255});
    CHECK(pixelAt(out, 2, 1, 0) == std::array<int, 4>{255, 255, 255, 0}); // see-through stays see-through
    // The sprite's settings change the params.
    const std::vector<std::string> settings{"amount=0", "flash=#ff0000"};
    BakeSettings s;
    s.params = paramValues(p, settings);
    out = run(p, pic, s);
    CHECK(pixelAt(out, 2, 0, 0) == std::array<int, 4>{40, 80, 120, 255});
    std::vector<std::string> edited = settings;
    setSetting(edited, "amount", std::vector<float>{0.25f});
    CHECK(edited[0] == "amount=0.25");
    setSetting(edited, "extra", std::vector<float>{1.0f, 2.0f});
    // Whatever is set can be read again.
    constexpr float kInfinite = std::numeric_limits<float>::infinity();
    for (const float v : {1e30f, -kInfinite, kInfinite, std::numeric_limits<float>::quiet_NaN()}) {
        const std::string text = formatSetting("amount", std::vector<float>{v, 0.5f});
        CHECK_MESSAGE(checkSetting(text).empty(), text);
    }
    CHECK(edited.back() == "extra=1,2");
    CHECK(findSetting(edited, "flash") == "#ff0000");
    s.params = paramValues(p, edited);
    out = run(p, pic, s);
    CHECK(pixelAt(out, 2, 0, 0) == std::array<int, 4>{94, 60, 90, 255});
}

TEST_CASE("Shaders: param settings are checked") {
    CHECK(checkSetting("strength=0.5").empty());
    CHECK(checkSetting("tint=#ff8800").empty());
    CHECK(checkSetting("dir=1, -1").empty());
    CHECK_FALSE(checkSetting("strength").empty());
    CHECK_FALSE(checkSetting("strength=").empty());
    CHECK_FALSE(checkSetting("strength=lots").empty());
    CHECK_FALSE(checkSetting("1x=2").empty());
    CHECK_FALSE(checkSetting("a=1,2,3,4,5").empty());
    CHECK(parseValue("0.25", 3) == std::array<float, 4>{0.25f, 0.25f, 0.25f, 0.25f});
    CHECK_FALSE(parseValue("1,2", 3).has_value());
    CHECK_FALSE(parseValue("#ffffff", 1).has_value());
    CHECK(parseValue("#00ff0080", 4) == std::array<float, 4>{0.0f, 1.0f, 0.0f, 128.0f / 255.0f});
}

TEST_CASE("Shaders: if, elseif and else choose per pixel") {
    const Program p = mustCompile(R"(
local x = uv.x
if x < 0.25 then
    color = #ff0000
elseif x < 0.5 then
    color.g = 1
    color.r = 0
else
    if uv.y > 0.5 then
        color = vec4(0, 0, 1, 1)
    end
end
)");
    TestPicture pic(4, 2, {10, 10, 10, 255});
    const auto out = run(p, pic);
    CHECK(pixelAt(out, 4, 0, 0) == std::array<int, 4>{255, 0, 0, 255});
    CHECK(pixelAt(out, 4, 1, 1) == std::array<int, 4>{0, 255, 10, 255});
    CHECK(pixelAt(out, 4, 2, 0) == std::array<int, 4>{10, 10, 10, 255});
    CHECK(pixelAt(out, 4, 3, 1) == std::array<int, 4>{0, 0, 255, 255});
}

TEST_CASE("Shaders: an outline in the margin, with an unrolled loop") {
    const Program p = mustCompile(R"(
margin 1
param edge = #ffff00
if color.a == 0 then
    local around = 0
    for i = 0, 3 do
        local dx = 0
        local dy = 0
        if i == 0 then dx = 1 elseif i == 1 then dx = -1 elseif i == 2 then dy = 1 else dy = -1 end
        around = max(around, sample(uv + vec2(dx, dy) * texel).a)
    end
    if around > 0 then color = edge end
end
)");
    CHECK(p.margin == 1);
    CHECK(p.code.size() <= static_cast<std::size_t>(kMaxSteps));
    TestPicture pic(3, 3, {0, 0, 0, 0});
    pic.set(1, 1, {9, 9, 9, 255});
    const auto out = run(p, pic);
    const int w = 5; // 3 + 2 * margin
    REQUIRE(out.size() == static_cast<std::size_t>(w * w * 4));
    CHECK(pixelAt(out, w, 2, 2) == std::array<int, 4>{9, 9, 9, 255});
    CHECK(pixelAt(out, w, 1, 2) == std::array<int, 4>{255, 255, 0, 255});
    CHECK(pixelAt(out, w, 2, 3) == std::array<int, 4>{255, 255, 0, 255});
    CHECK(pixelAt(out, w, 1, 1)[3] == 0); // corners: not next to the pixel
    CHECK(pixelAt(out, w, 0, 0)[3] == 0);
}

TEST_CASE("Shaders: smooth pictures mix the nearest pixels") {
    const Program p = mustCompile("color = sample(uv + vec2(0.5, 0) * texel)");
    TestPicture pic(2, 1, {0, 0, 0, 255});
    pic.set(1, 0, {200, 100, 0, 255});
    BakeSettings s;
    s.smooth = true;
    const auto out = run(p, pic, s);
    CHECK(pixelAt(out, 2, 0, 0) == std::array<int, 4>{100, 50, 0, 255});
    // Pixel art reads the pixel there.
    const auto sharp = run(p, pic);
    CHECK(pixelAt(sharp, 2, 0, 0) == std::array<int, 4>{200, 100, 0, 255});
}

TEST_CASE("Shaders: safe arithmetic on every input") {
    const Program p = mustCompile(R"(
local zero = uv.x - uv.x
local big = 1e18
color.r = 1 / zero + sqrt(-1) + log(zero) + mod(3, zero) + pow(zero - 1, 0.5)
color.g = clamp(big * big * big - big * big * big, 0, 1)
color.b = step(0.5, uv.x) + atan(zero, zero)
color.a = 1
)");
    TestPicture pic(2, 1, {50, 50, 50, 255});
    const auto out = run(p, pic);
    CHECK(pixelAt(out, 2, 0, 0) == std::array<int, 4>{0, 0, 0, 255});
    CHECK(pixelAt(out, 2, 1, 0) == std::array<int, 4>{0, 0, 255, 255});
}

TEST_CASE("Shaders: time, random and premultiplying") {
    const Program p =
        mustCompile("color.r = fract(time)\ncolor.g = random(floor(pixel))\ncolor.b = noise(pixel * 0.5)");
    CHECK(p.usesTime);
    TestPicture pic(8, 1, {0, 0, 0, 128});
    BakeSettings s;
    s.time = 2.25f;
    s.premultiply = true;
    const auto out = run(p, pic, s);
    const auto again = run(p, pic, s);
    CHECK(out == again);
    CHECK(pixelAt(out, 8, 0, 0)[0] == static_cast<int>(std::floor(0.25f * (128.0f / 255.0f) * 255.0f + 0.5f)));
    bool varied = false;
    for (int x = 1; x < 8; ++x)
        varied = varied || pixelAt(out, 8, x, 0)[1] != pixelAt(out, 8, 0, 0)[1];
    CHECK(varied);
}

TEST_CASE("Shaders: fixed sums are worked out while compiling") {
    const Program p = mustCompile("color = vec4(0.5 * 2, sin(0), 1 - 1, 1)");
    CHECK(p.code.size() == 1); // one step: put the fixed colour in
    const Program q = mustCompile("for i = 1, 64 do if i == 100 then color = color * 2 end end");
    CHECK(q.code.empty());
    // The same shader always compiles to the same steps; another one differs.
    CHECK(mustCompile("color = vec4(1)").hash == mustCompile("color = vec4(1)").hash);
    CHECK(mustCompile("color = vec4(1)").hash != mustCompile("color = vec4(0.5)").hash);
}

TEST_CASE("Shaders: problems are told with their line") {
    CHECK(problem("color = colr") == "line 1: unknown name 'colr'. Did you mean 'color'?");
    CHECK(problem("\n\ncolor = mix(color, color)").starts_with("line 3: mix needs 3 values"));
    CHECK(problem("local a = uv + color").find("a vec2 and a vec4 (a colour) cannot be used together") !=
          std::string::npos);
    CHECK(problem("while true do end").find("only 'for' loops") != std::string::npos);
    CHECK(problem("uv = vec2(0)").find("cannot be changed") != std::string::npos);
    CHECK(problem("if true then param a = 1 end").find("top of the shader") != std::string::npos);
    CHECK(problem("margin 40").find("from 0 to 32") != std::string::npos);
    CHECK(problem("if uv.x then color = #000000").find("'end' is missing") != std::string::npos);
    CHECK(problem("for i = 1, 1000 do end").find("at most 64 times") != std::string::npos);
    CHECK(problem("for i = 1, uv.x do end").find("fixed number") != std::string::npos);
    CHECK(problem("param a = uv.x").find("fixed number") != std::string::npos);
    CHECK(problem("color.rr = vec2(1)").find("twice") != std::string::npos);
    CHECK(problem("color.q = 1").find("not valid") != std::string::npos);
    CHECK(problem("local x = 1\nx = vec2(1, 2)").starts_with("line 2:"));
    CHECK(problem("color = \"red\"").find("no tables or text") != std::string::npos);
    CHECK(problem("local function f() end").find("cannot make functions") != std::string::npos);
    // A reserved word as a param's name is told on its own line, not where it is used.
    CHECK(problem("param from = #ff0000\ncolor = from") == "line 1: 'from' is a word of the language and cannot "
                                                           "name a param");
    CHECK(problem("color = (((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((1)))))))))))))))"
                  "))))))))))))))))))))))))))))))))))))))))))))))))))))))")
              .find("nested too deeply") != std::string::npos);
    // Too long: 70 samples each need two steps.
    std::string longShader;
    for (int i = 0; i < 140; ++i)
        longShader += std::format("color = color + sample(uv * {})\n", i + 2);
    CHECK(problem(longShader).find("too long") != std::string::npos);
    // Too many locals at once.
    std::string locals;
    for (int i = 0; i < 40; ++i)
        locals += std::format("local v{} = uv.x * {}\n", i, i + 2);
    CHECK(problem(locals).find("too many values at once") != std::string::npos);
}

TEST_CASE("Shaders: the machine's step names") {
    CHECK(opName(Op::Mov) == "Mov");
    CHECK(opName(Op::Noise) == "Noise");
    CHECK(opName(Op::Count) == "?");
    CHECK(builtInFunctions().size() >= 30);
    CHECK(bakeCost(plainProgram(), 10, 10) == 100);
}
