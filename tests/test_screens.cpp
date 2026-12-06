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

// Screens that scale (docs/input-devices.md#text-size, docs/game-ui.md#phones-and-tablets).
#include "px/render/DeviceScreens.hpp"
#include "px/render/ScaledRenderer.hpp"

TEST_CASE("Screens: the player's text grows on large screens, never shrinks a pixel game's") {
    render::UiScaleInput in;
    // A pixel game at 3x in a 960 x 540 window: drawn in game pixels, as before.
    in.screen = {320, 180};
    in.gameScale = 3.0f;
    auto ui = render::computeUiScale(in);
    CHECK(ui.factor == doctest::Approx(1.0f));
    CHECK(ui.size.x == doctest::Approx(320.0f));
    // The same on an iPhone held sideways (6x, three pixels a point).
    in.gameScale = 6.0f;
    in.displayScale = 3.0f;
    CHECK(render::computeUiScale(in).factor == doctest::Approx(1.0f));
    // A 1280 x 720 game at 1x: letters two screen pixels a pixel (16 points).
    in.screen = {1280, 720};
    in.gameScale = 1.0f;
    in.displayScale = 1.0f;
    ui = render::computeUiScale(in);
    CHECK(ui.factor == doctest::Approx(2.0f));
    CHECK(ui.screenPerPixel == doctest::Approx(2.0f));
    CHECK(ui.size.x == doctest::Approx(640.0f));
    // On a phone that game is drawn at 0.92x: whole screen pixels a letter pixel all the same.
    in.gameScale = 1116.0f / 720.0f;
    in.displayScale = 3.0f;
    ui = render::computeUiScale(in);
    CHECK(ui.screenPerPixel == doctest::Approx(6.0f));
    CHECK(ui.factor * in.gameScale == doctest::Approx(6.0f));
    // Larger text, but never so large that the menu stops fitting.
    in.textSize = 2.0f;
    ui = render::computeUiScale(in);
    CHECK(ui.screenPerPixel > 6.0f);
    CHECK(ui.size.x >= 200.0f - 0.01f);
    CHECK(ui.size.y >= 112.0f - 0.01f);
    CHECK(ui.screenPerPixel == std::floor(ui.screenPerPixel));
    // A game smaller than the menu's least size keeps its own pixels.
    in.screen = {160, 144};
    in.gameScale = 2.0f;
    in.displayScale = 1.0f;
    in.textSize = 2.0f;
    CHECK(render::computeUiScale(in).factor == doctest::Approx(1.0f));
}

TEST_CASE("Screens: phones, tablets and computers; screen items crisp at whole pixels") {
    using render::ScreenKind;
    CHECK(render::screenKind({1920, 1080}, 3.78f, false) == ScreenKind::Computer);
    CHECK(render::screenKind({2556, 1179}, 460.0f / 25.4f, true) == ScreenKind::Phone);  // 65 mm
    CHECK(render::screenKind({2360, 1640}, 264.0f / 25.4f, true) == ScreenKind::Tablet); // 158 mm
    CHECK(render::screenKind({640, 320}, 0.0f, true) == ScreenKind::Phone);
    CHECK(std::string(render::screenKindName(ScreenKind::Tablet)) == "tablet");
    CHECK(render::screenItemScale(1.0f, 6.0f, true) == doctest::Approx(1.0f));
    CHECK(render::screenItemScale(0.5f, 6.0f, true) == doctest::Approx(1.0f));
    CHECK(render::screenItemScale(1.25f, 6.0f, true) == doctest::Approx(8.0f / 6.0f)); // 7.5 -> 8 screen pixels
    CHECK(render::screenItemScale(1.25f, 0.92f, false) == doctest::Approx(1.25f));
}

TEST_CASE("Screens: device previews have their real shapes, held either way") {
    REQUIRE(render::deviceScreens().size() >= 5);
    const render::DeviceScreen* iphone = render::findDeviceScreen("iphone-14-pro");
    REQUIRE(iphone != nullptr);
    CHECK(render::findDeviceScreen("toaster") == nullptr);
    const auto upright = render::deviceView(*iphone, false);
    CHECK(upright.pixels == Vec2i{1179, 2556});
    CHECK(upright.safe.y == doctest::Approx(177.0f));
    const auto sideways = render::deviceView(*iphone, true);
    CHECK(sideways.pixels == Vec2i{2556, 1179});
    CHECK(sideways.safe.x == doctest::Approx(177.0f));
    CHECK(sideways.safe.h == doctest::Approx(1179.0f - 63.0f));
    // The Dynamic Island turns to the left edge, still centred.
    CHECK(sideways.cutout.x == doctest::Approx(33.0f));
    CHECK(sideways.cutout.y + sideways.cutout.h * 0.5f == doctest::Approx(1179.0f * 0.5f).epsilon(0.01));
    // Computers stand one way only.
    const auto* computer = render::findDeviceScreen("computer");
    REQUIRE(computer != nullptr);
    CHECK(render::deviceView(*computer, false).pixels == render::deviceView(*computer, true).pixels);
    for (const auto& d : render::deviceScreens()) {
        const auto v = render::deviceView(d, true);
        CHECK(v.safe.w > 0.0f);
        CHECK(v.safe.h > 0.0f);
        CHECK(d.displayScale >= 1.0f);
    }
    // A 320 x 180 game on the iPhone held sideways, as Studio previews it.
    render::PresentationInput in;
    in.base = {320, 180};
    in.safe = sideways.safe;
    in.expand = true;
    const auto shown = computePresentation(in);
    CHECK(shown.scale == doctest::Approx(6.0f));
    CHECK(shown.size.x > 320);
    CHECK(inside(shown.area, sideways.safe));
}

TEST_CASE("Screens: the creator's phone and tablet scales are kept in project.json (only when changed)") {
    std::ifstream in(std::string(PX_EXAMPLES_DIR) + "/platformer/project.json");
    const std::string example((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto parsed = project::parseProjectManifest(example, "project.json");
    REQUIRE(parsed.ok());
    project::ProjectManifest m = parsed.value();
    CHECK(m.settings.display.phoneScreenScale == doctest::Approx(1.0f));
    std::string saved = project::serializeProjectManifest(m);
    CHECK(saved.find("screenScale") == std::string::npos);
    m.settings.display.phoneScreenScale = 1.35f;
    saved = project::serializeProjectManifest(m);
    CHECK(saved.find("\"phones\": 1.35") != std::string::npos);
    CHECK(saved.find("tablets") == std::string::npos);
    auto back = project::parseProjectManifest(saved, "project.json");
    REQUIRE(back.ok());
    CHECK(back->settings.display.phoneScreenScale == doctest::Approx(1.35f));
    CHECK(back->settings.display.tabletScreenScale == doctest::Approx(1.0f));
    std::string wrong = saved;
    wrong.replace(wrong.find("1.35"), 4, "9.00");
    auto bad = project::parseProjectManifest(wrong, "project.json");
    REQUIRE_FALSE(bad.ok());
    CHECK(bad.error().message.find("screenScale.phones") != std::string::npos);
    wrong = saved;
    wrong.replace(wrong.find("\"phones\""), 8, "\"phone\"");
    CHECK_FALSE(project::parseProjectManifest(wrong, "project.json").ok());
    // The top-down example shows its score larger on phones.
    std::ifstream td(std::string(PX_EXAMPLES_DIR) + "/topdown/project.json");
    const std::string topdown((std::istreambuf_iterator<char>(td)), std::istreambuf_iterator<char>());
    CHECK(project::parseProjectManifest(topdown, "project.json")->settings.display.phoneScreenScale ==
          doctest::Approx(1.5f));
}

namespace {
// Counts what reaches the real renderer.
class CountingRenderer final : public render::IRenderer2D {
public:
    std::vector<Rect> fills;
    std::vector<std::pair<Vec2, float>> texts;
    std::vector<Rect> sprites;
    render::TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override { return 1; }
    void destroyTexture(render::TextureHandle) override {}
    [[nodiscard]] Vec2i textureSize(render::TextureHandle) const override { return {8, 8}; }
    void beginFrame(Color) override {}
    void drawSprite(const render::SpriteDraw& d) override { sprites.push_back(d.dest); }
    void fillRect(const Rect& r, Color) override { fills.push_back(r); }
    void drawRect(const Rect& r, Color) override { fills.push_back(r); }
    void drawDebugText(Vec2 p, std::string_view, Color) override { texts.push_back({p, 1.0f}); }
    void drawDebugTextScaled(Vec2 p, std::string_view, Color, float s) override { texts.push_back({p, s}); }
    void endFrame() override {}
};
} // namespace

TEST_CASE("Screens: the scaled renderer turns UI pixels into game pixels") {
    CountingRenderer target;
    render::ScaledRenderer ui(target, 1.0f);
    ui.drawDebugText({4, 5}, "A", colors::white);
    REQUIRE(target.texts.size() == 1);
    CHECK(target.texts[0].second == doctest::Approx(1.0f)); // factor 1: exactly as before
    ui.setFactor(3.0f);
    ui.drawDebugText({4, 5}, "A", colors::white);
    CHECK(target.texts[1].first.x == doctest::Approx(12.0f));
    CHECK(target.texts[1].second == doctest::Approx(3.0f));
    ui.fillRect({1, 2, 10, 20}, colors::white);
    CHECK(target.fills.back().w == doctest::Approx(30.0f));
    // An outline is one UI pixel thick: four bars of 3 game pixels.
    target.fills.clear();
    ui.drawRect({0, 0, 10, 10}, colors::white);
    REQUIRE(target.fills.size() == 4);
    CHECK(target.fills[0].h == doctest::Approx(3.0f));
    render::SpriteDraw d;
    d.dest = {2, 2, 4, 4};
    ui.drawSprite(d);
    CHECK(target.sprites.back().x == doctest::Approx(6.0f));
    CHECK(ui.fromGame(Vec2{30, 60}).y == doctest::Approx(20.0f));
}
