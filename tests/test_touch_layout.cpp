// Touch controls laid out by the creator (project settings) and changed by
// players for themselves (docs/input-devices.md#your-layout).
#include <doctest.h>

#include "px/project/Project.hpp"
#include "px/runtime/TouchControls.hpp"

#include <cmath>
#include <fstream>
#include <iterator>
#include <string>

using namespace px;
using namespace px::runtime;

namespace {

ActionSet fiveActions() {
    project::InputConfig input;
    input.actions = {{"move_left", {Key::Left}}, {"move_right", {Key::Right}}, {"jump", {Key::Z}},
                     {"attack", {Key::X}},       {"use", {Key::C}},            {"dash", {Key::V}},
                     {"map", {Key::M}}};
    return ActionSet(input);
}

Vec2 centreOf(const TouchButton& b) { return {b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f}; }

const TouchButton* button(const TouchControls& t, std::string_view action) {
    for (const auto& b : t.buttons()) {
        if (b.action == action) return &b;
    }
    return nullptr;
}

constexpr float kPerMm = 2.8f; // a phone held sideways, 320 x 180

} // namespace

TEST_CASE("Touch layout: automatic without a creator's layout") {
    const ActionSet actions = fiveActions();
    const TouchControls t(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, kPerMm, 1.0f});
    REQUIRE(t.buttons().size() == 4); // the first four actions that are not move_
    CHECK(t.buttons()[0].action == "jump");
    CHECK(t.buttons()[3].action == "dash");
    CHECK(button(t, "map") == nullptr);
    CHECK(t.buttons()[0].label == "JUMP");
}

TEST_CASE("Touch layout: the creator chooses the buttons, their places, sizes and labels") {
    const ActionSet actions = fiveActions();
    project::TouchSettings game;
    game.stickAt = {0.2f, 0.7f};
    game.stickMm = 30.0f;
    game.buttons = {{"map", "MAP", {0.9f, 0.15f}, 10.0f},
                    {"jump", "", {-1.0f, -1.0f}, 0.0f},
                    {"nothing", "", {0.5f, 0.5f}, 0.0f}, // not one of the game's actions: left out
                    {"move_left", "", {0.5f, 0.5f}, 0.0f}}; // the joystick's job: left out
    TouchLayout layout{TouchStyle::FloatingStick, kPerMm, 1.0f};
    layout.game = &game;
    const TouchControls t(actions, {320, 180}, layout);
    REQUIRE(t.buttons().size() == 2);
    const TouchButton* map = button(t, "map");
    REQUIRE(map != nullptr);
    CHECK(map->label == "MAP");
    CHECK(map->primary); // the first in the creator's list
    CHECK(centreOf(*map).x == doctest::Approx(0.9f * 320).epsilon(0.01));
    CHECK(centreOf(*map).y == doctest::Approx(0.15f * 180).epsilon(0.05));
    CHECK(map->area.w == doctest::Approx(10.0f * kPerMm).epsilon(0.03));
    const TouchButton* jump = button(t, "jump");
    REQUIRE(jump != nullptr);
    CHECK(jump->label == "JUMP");
    CHECK(centreOf(*jump).x > 200.0f); // placed automatically, bottom right
    CHECK(t.stick().base.x == doctest::Approx(0.2f * 320).epsilon(0.01));
    CHECK(t.stick().radius == doctest::Approx(15.0f * kPerMm).epsilon(0.03));
    // Controls stay on the screen however near the edge they are put.
    project::TouchSettings edge;
    edge.stickAt = {0.0f, 1.0f};
    edge.buttons = {{"jump", "", {1.0f, 0.0f}, 20.0f}};
    layout.game = &edge;
    const TouchControls e(actions, {320, 180}, layout);
    const TouchButton& b = e.buttons().front();
    CHECK(b.area.x >= 0.0f);
    CHECK(b.area.y >= 0.0f);
    CHECK(b.area.x + b.area.w <= 320.0f);
    CHECK(e.stick().base.x - e.stick().radius >= -0.5f);
    CHECK(e.stick().base.y + e.stick().radius <= 180.5f);
}

TEST_CASE("Touch layout: a player's changes win, for this game's buttons only") {
    const ActionSet actions = fiveActions();
    project::TouchSettings game;
    game.buttons = {{"jump", "", {0.9f, 0.8f}, 15.0f}, {"attack", "HIT", {0.75f, 0.85f}, 0.0f}};
    project::TouchSettings mine;
    mine.buttons = {{"attack", "", {0.6f, 0.5f}, 20.0f}, {"map", "", {0.5f, 0.5f}, 0.0f}};
    mine.stickAt = {0.8f, 0.7f}; // steering with the right thumb
    TouchLayout layout{TouchStyle::FloatingStick, kPerMm, 1.0f};
    layout.game = &game;
    layout.player = &mine;
    TouchControls t(actions, {320, 180}, layout);
    REQUIRE(t.buttons().size() == 2); // the player cannot add the creator's missing "map"
    const TouchButton* attack = button(t, "attack");
    REQUIRE(attack != nullptr);
    CHECK(attack->label == "HIT"); // the creator's label stays
    CHECK(centreOf(*attack).x == doctest::Approx(0.6f * 320).epsilon(0.01));
    CHECK(attack->area.w == doctest::Approx(20.0f * kPerMm).epsilon(0.03));
    const TouchButton* jump = button(t, "jump");
    CHECK(centreOf(*jump).x == doctest::Approx(0.9f * 320).epsilon(0.01)); // unchanged

    // The joystick on the right: the floating one starts on the right half.
    CHECK(t.stick().base.x == doctest::Approx(0.8f * 320).epsilon(0.01));
    std::vector<TouchFinger> fingers{{1, {40, 150}}};
    t.update(fingers);
    CHECK_FALSE(t.stick().active);
    fingers = {{2, {260, 70}}};
    t.update(fingers);
    CHECK(t.stick().active);
    // A finger on a button there still presses the button.
    fingers = {{3, centreOf(*jump)}};
    t.update(fingers);
    CHECK_FALSE(t.stick().active);
    CHECK((t.held() & (1u << 2)) != 0u);
}

TEST_CASE("Touch layout: finding controls to move and resize them") {
    const ActionSet actions = fiveActions();
    const TouchControls t(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, kPerMm, 1.25f});
    CHECK(t.pixelsPerMm() == doctest::Approx(kPerMm * 1.25f));
    const auto stick = t.control(kStickControl);
    REQUIRE(stick);
    CHECK(t.controlAt(stick->centre) == std::string(kStickControl));
    const TouchButton& jump = t.buttons().front();
    CHECK(t.controlAt(centreOf(jump)) == std::string("jump"));
    const auto c = t.control("jump");
    REQUIRE(c);
    CHECK(c->width == doctest::Approx(jump.area.w));
    CHECK_FALSE(t.controlAt({160, 20}));
    CHECK_FALSE(t.control("map"));
    // The direction pad is moved as the joystick is.
    const TouchControls pad(actions, {320, 180}, TouchLayout{TouchStyle::DPad, kPerMm, 1.0f});
    const auto p = pad.control(kStickControl);
    REQUIRE(p);
    CHECK(pad.controlAt(p->centre) == std::string(kStickControl));
    project::TouchSettings moved;
    moved.stickAt = {0.5f, 0.5f};
    TouchLayout layout{TouchStyle::DPad, kPerMm, 1.0f};
    layout.player = &moved;
    const TouchControls pad2(actions, {320, 180}, layout);
    CHECK(pad2.control(kStickControl)->centre.x == doctest::Approx(160));
    std::uint32_t right = 0;
    for (const auto& b : pad2.buttons()) {
        if (b.label == ">") right = b.actions;
    }
    const TouchFinger f{1, {160 + 20, 90}};
    TouchControls pad3 = pad2;
    pad3.update(std::span(&f, 1));
    CHECK(pad3.held() == right);
}

TEST_CASE("Touch layout: kept in project.json (only when changed) and in a player's file") {
    // The platformer example makes its jump button larger (17 mm).
    {
        std::ifstream platformer(std::string(PX_EXAMPLES_DIR) + "/platformer/project.json");
        const std::string text((std::istreambuf_iterator<char>(platformer)), std::istreambuf_iterator<char>());
        auto example = project::parseProjectManifest(text, "project.json");
        REQUIRE(example.ok());
        REQUIRE(example->settings.touch.find("jump") != nullptr);
        CHECK(example->settings.touch.find("jump")->sizeMm == doctest::Approx(17.0f));
    }
    std::ifstream in(std::string(PX_EXAMPLES_DIR) + "/topdown/project.json");
    const std::string example((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto parsed = project::parseProjectManifest(example, "project.json");
    REQUIRE(parsed.ok());
    project::ProjectManifest m = parsed.value();
    CHECK(project::serializeProjectManifest(m).find("touchControls") == std::string::npos);
    m.settings.touch.show = false;
    m.settings.touch.stickAt = {0.25f, 0.75f};
    m.settings.touch.stickMm = 26.0f;
    m.input.actions.push_back({"jump", {}});
    m.input.actions.push_back({"restart", {}});
    m.settings.touch.buttons = {{"jump", "UP!", {0.875f, 0.75f}, 14.0f}, {"restart", "", {-1, -1}, 0.0f}};
    const std::string saved = project::serializeProjectManifest(m);
    auto back = project::parseProjectManifest(saved, "project.json");
    REQUIRE_MESSAGE(back.ok(), (back.ok() ? "" : back.error().message));
    CHECK(back->settings.touch == m.settings.touch);

    const auto bad = [&](const std::string& from, const std::string& to) {
        std::string text = saved;
        const auto at = text.find(from);
        REQUIRE(at != std::string::npos);
        text.replace(at, from.size(), to);
        auto r = project::parseProjectManifest(text, "project.json");
        CHECK_FALSE(r.ok());
        return r.ok() ? std::string() : r.error().message;
    };
    CHECK(bad("\"UP!\"", "\"LONG LABEL\"").find("at most 8") != std::string::npos);
    CHECK(bad("14", "3").find("millimetres") != std::string::npos);
    CHECK(bad("0.875", "1.5").find("share of the screen") != std::string::npos);
    CHECK(bad("\"restart\"", "\"jump\"").find("has a button already") != std::string::npos);

    // A player's own layout for one game.
    project::TouchSettings mine;
    mine.stickAt = {0.8f, 0.6f};
    mine.buttons = {{"jump", "", {0.1f, 0.8f}, 18.0f}};
    const std::string file = project::serializeTouchLayout(mine);
    auto loaded = project::parseTouchLayout(file, "layout.json");
    REQUIRE(loaded.ok());
    CHECK(*loaded == mine);
    CHECK(project::parseTouchLayout(project::serializeTouchLayout({}), "layout.json")->buttons.empty());
    CHECK_FALSE(project::parseTouchLayout("{\"format\": \"px.project\"}", "layout.json").ok());
    CHECK_FALSE(project::parseTouchLayout("not json", "layout.json").ok());
}

TEST_CASE("Touch layout: a game that draws its own controls keeps only the pause button") {
    const ActionSet actions = fiveActions();
    project::TouchSettings game;
    game.show = false;
    TouchLayout layout{TouchStyle::FloatingStick, kPerMm, 1.0f};
    layout.game = &game;
    TouchControls t(actions, {320, 180}, layout);
    CHECK(t.buttons().empty());
    CHECK_FALSE(t.stick().shown);
    CHECK(t.pauseButton().w > 0.0f);
    const TouchFinger f{1, {40, 150}};
    t.update(std::span(&f, 1));
    CHECK_FALSE(t.move());
    CHECK(t.held() == 0u);
}

TEST_CASE("Touch layout: a game held upright gets controls of the same size") {
    const ActionSet actions = fiveActions();
    const TouchControls wide(actions, {349, 180}, TouchLayout{TouchStyle::FloatingStick, kPerMm, 1.0f});
    const TouchControls tall(actions, {180, 349}, TouchLayout{TouchStyle::FloatingStick, kPerMm, 1.0f});
    CHECK(tall.stick().radius == doctest::Approx(wide.stick().radius));
    CHECK(tall.pauseButton().w == doctest::Approx(wide.pauseButton().w));
    REQUIRE(tall.buttons().size() == wide.buttons().size());
    for (std::size_t i = 0; i < tall.buttons().size(); ++i) {
        const auto& b = tall.buttons()[i];
        CHECK(b.area.w == doctest::Approx(wide.buttons()[i].area.w));
        CHECK(b.area.x >= 0.0f);
        CHECK(b.area.x + b.area.w <= 180.0f);
        CHECK(b.area.y + b.area.h <= 349.0f);
    }
    // Even without a known density (sizes from the short side).
    const TouchControls a(actions, {320, 180}, TouchLayout{});
    const TouchControls b(actions, {180, 320}, TouchLayout{});
    CHECK(a.buttons().front().area.w == doctest::Approx(b.buttons().front().area.w));
}
