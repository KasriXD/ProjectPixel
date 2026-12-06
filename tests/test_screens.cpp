// Every screen shape (docs/input-devices.md#screen-shapes): where the game's
// picture goes inside a screen's safe area, Expand, and how a game is held.
#include <doctest.h>

#include "px/project/Project.hpp"
#include "px/render/Presentation.hpp"

#include <fstream>
#include <iterator>
#include <string>

using namespace px;
using render::computePresentation;
using render::PresentationInput;

namespace {
bool inside(const Rect& inner, const Rect& outer) {
    return inner.x >= outer.x - 0.01f && inner.y >= outer.y - 0.01f && inner.x + inner.w <= outer.x + outer.w + 0.01f &&
           inner.y + inner.h <= outer.y + outer.h + 0.01f;
}
} // namespace

TEST_CASE("Screens: the game fits inside the safe area, at whole-number scales") {
    // A phone held sideways, 2340 x 1080 pixels, a notch on the left and a
    // home bar at the bottom.
    PresentationInput in;
    in.base = {320, 180};
    in.safe = {132, 0, 2340 - 132 - 132, 1080 - 63};
    const auto crisp = computePresentation(in);
    CHECK(crisp.size == Vec2i{320, 180});
    CHECK(crisp.scale == doctest::Approx(5.0f)); // 1017 / 180 = 5.65 -> 5
    CHECK(inside(crisp.area, in.safe));
    CHECK(crisp.area.w == doctest::Approx(1600.0f));
    CHECK(crisp.area.x + crisp.area.w * 0.5f == doctest::Approx(1170.0f).epsilon(0.001)); // centred in the safe area
    in.integer = false;
    const auto fit = computePresentation(in);
    CHECK(fit.scale == doctest::Approx(1017.0f / 180.0f));
    CHECK(inside(fit.area, in.safe));
    // A window smaller than the game: shrunk smoothly, never cropped.
    in.integer = true;
    in.safe = {0, 0, 200, 150};
    const auto small = computePresentation(in);
    CHECK(small.scale == doctest::Approx(200.0f / 320.0f));
    CHECK(inside(small.area, in.safe));
}

TEST_CASE("Screens: Expand shows more of the world on the longer side, never less") {
    PresentationInput in;
    in.base = {320, 180};
    in.expand = true;
    in.safe = {0, 0, 2400, 1080}; // 20:9
    const auto wide = computePresentation(in);
    CHECK(wide.scale == doctest::Approx(6.0f));
    CHECK(wide.size == Vec2i{400, 180});
    CHECK(wide.area.w == doctest::Approx(2400.0f));
    // A tablet (4:3): taller instead.
    in.safe = {0, 0, 2048, 1536};
    const auto tablet = computePresentation(in);
    CHECK(tablet.size.x == 320);
    CHECK(tablet.size.y == 1536 / 6);
    CHECK(inside(tablet.area, in.safe));
    // At most twice as long: a very long window keeps borders past that.
    in.safe = {0, 0, 4000, 180};
    const auto longest = computePresentation(in);
    CHECK(longest.size == Vec2i{640, 180});
    CHECK(longest.area.w == doctest::Approx(640.0f));
    // A game held upright on a tall phone with a notch at the top.
    in.base = {180, 320};
    in.safe = {0, 141, 1170, 2532 - 141 - 102};
    const auto tall = computePresentation(in);
    CHECK(tall.size.x == 180);
    CHECK(tall.size.y > 320);
    CHECK(tall.scale == doctest::Approx(6.0f));
    CHECK(inside(tall.area, in.safe));
    // The same shape as the game: nothing to add.
    in.base = {320, 180};
    in.safe = {0, 0, 1920, 1080};
    CHECK(computePresentation(in).size == Vec2i{320, 180});
}

TEST_CASE("Screens: orientation and fit are kept in project.json (only when changed)") {
    std::ifstream in(std::string(PX_EXAMPLES_DIR) + "/platformer/project.json");
    const std::string example((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto parsed = project::parseProjectManifest(example, "project.json");
    REQUIRE(parsed.ok());
    project::ProjectManifest m = parsed.value();
    CHECK(m.settings.display.orientation == project::Orientation::Auto);
    CHECK(m.settings.display.heldAs() == project::Orientation::Landscape);
    CHECK(m.settings.display.fit == project::ScreenFit::Bars);
    std::string saved = project::serializeProjectManifest(m);
    CHECK(saved.find("\"orientation\"") == std::string::npos);
    CHECK(saved.find("\"fit\"") == std::string::npos);
    m.settings.display.orientation = project::Orientation::Portrait;
    m.settings.display.fit = project::ScreenFit::Expand;
    saved = project::serializeProjectManifest(m);
    auto back = project::parseProjectManifest(saved, "project.json");
    REQUIRE(back.ok());
    CHECK(back->settings.display.orientation == project::Orientation::Portrait);
    CHECK(back->settings.display.fit == project::ScreenFit::Expand);
    std::string wrong = saved;
    wrong.replace(wrong.find("\"portrait\""), 10, "\"upright\"");
    auto bad = project::parseProjectManifest(wrong, "project.json");
    REQUIRE_FALSE(bad.ok());
    CHECK(bad.error().message.find("unknown orientation 'upright'") != std::string::npos);
    wrong = saved;
    wrong.replace(wrong.find("\"expand\""), 8, "\"zoom\"");
    CHECK_FALSE(project::parseProjectManifest(wrong, "project.json").ok());
    // Auto goes by the resolution's shape.
    project::DisplaySettings upright;
    upright.virtualResolution = {180, 320};
    CHECK(upright.heldAs() == project::Orientation::Portrait);
    upright.orientation = project::Orientation::Any;
    CHECK(upright.heldAs() == project::Orientation::Any);
    // The top-down example shows more of the world on wide phones.
    std::ifstream td(std::string(PX_EXAMPLES_DIR) + "/topdown/project.json");
    const std::string topdown((std::istreambuf_iterator<char>(td)), std::istreambuf_iterator<char>());
    CHECK(project::parseProjectManifest(topdown, "project.json")->settings.display.fit == project::ScreenFit::Expand);
}
