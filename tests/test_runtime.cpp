#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/project/Project.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/runtime/Input.hpp"
#include "px/runtime/InputScript.hpp"
#include "px/runtime/Leaderboards.hpp"
#include "px/runtime/TouchControls.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

using namespace px;
using namespace px::scene;
using namespace px::runtime;

namespace {

const std::string kExampleDir = std::string(PX_EXAMPLES_DIR) + "/platformer";

project::ProjectManifest testProject() {
    project::ProjectManifest m;
    m.name = "Test";
    m.settings.tickRate = 60;
    m.input.actions = {{"move_left", {Key::Left}}, {"move_right", {Key::Right}}, {"jump", {Key::Space}}};
    return m;
}

// A 40-tile-wide floor at row 10 (top y = 160), with a ledge ending at
// column 20 when `withGap` is set.
Scene floorScene(bool withGap = false) {
    Scene scene;
    const Entity level = scene.createEntity("Level");
    scene.set(level, Transform{});
    Tilemap map;
    map.width = 40;
    map.height = 12;
    map.tiles.assign(40 * 12, -1);
    for (int x = 0; x < 40; ++x) {
        if (withGap && x >= 20) continue;
        map.tiles[static_cast<std::size_t>(10 * 40 + x)] = 0;
        map.tiles[static_cast<std::size_t>(11 * 40 + x)] = 0;
    }
    scene.set(level, map);
    return scene;
}

Entity addPlayer(Scene& scene, Vec2 position) {
    const Entity p = scene.createEntity("Player");
    scene.set(p, Transform{position});
    scene.set(p, BoxCollider{{10, 14}, {0, 0}, false});
    scene.set(p, KinematicBody{});
    scene.set(p, PlatformerController{});
    scene.set(p, Player{});
    return p;
}

InputFrame hold(const GameSession& s, std::initializer_list<std::string_view> names, std::uint32_t previous = 0) {
    std::uint32_t held = 0;
    for (auto n : names) held |= 1u << s.actions().find(n);
    return InputFrame::fromHeld(held, previous);
}

void run(GameSession& s, int ticks, const InputFrame& frame = {}) {
    for (int i = 0; i < ticks; ++i) s.tick(frame);
}

// Dereferences a component pointer, failing the test cleanly if it is missing.
template <class T>
T& need(T* component) {
    if (component == nullptr) throw std::runtime_error("expected component is missing");
    return *component;
}

const Transform& transformOf(GameSession& s, Entity e) { return need(s.scene().tryGet<Transform>(e)); }
const KinematicBody& bodyOf(GameSession& s, Entity e) { return need(s.scene().tryGet<KinematicBody>(e)); }

// Starts a session; scenes in these tests have no scripts unless a library is given.
std::unique_ptr<GameSession> makeSession(const project::ProjectManifest& project, Scene scene,
                                         std::shared_ptr<const scripting::ScriptLibrary> scripts = nullptr) {
    auto session = GameSession::create(project, std::move(scene), std::move(scripts));
    if (!session) throw std::runtime_error(session.error().message);
    return std::move(session.value());
}

// Holds jump for `holdTicks` (from the ground) and returns the highest point
// reached, as the smallest Y of the player's position.
float jumpApex(int holdTicks) {
    Scene scene = floorScene();
    const Entity p = addPlayer(scene, {100, 153});
    auto sOwner = makeSession(testProject(), std::move(scene));
    GameSession& s = *sOwner;
    run(s, 5);
    const std::uint32_t jumpBit = 1u << s.actions().find("jump");
    float apex = transformOf(s, p).position.y;
    std::uint32_t previous = 0;
    for (int i = 0; i < 90; ++i) {
        const std::uint32_t held = i < holdTicks ? jumpBit : 0u;
        s.tick(InputFrame::fromHeld(held, previous));
        previous = held;
        apex = std::min(apex, transformOf(s, p).position.y);
    }
    return apex;
}

} // namespace

TEST_CASE("Player falls, lands and stays grounded") {
    Scene scene = floorScene();
    const Entity p = addPlayer(scene, {100, 100});
    auto sOwner = makeSession(testProject(), std::move(scene));
    GameSession& s = *sOwner;
    run(s, 60);
    CHECK(bodyOf(s, p).onGround);
    CHECK(transformOf(s, p).position.y == doctest::Approx(160.0f - 7.0f)); // collider bottom on the floor
    run(s, 120);
    CHECK(bodyOf(s, p).onGround);
    CHECK(transformOf(s, p).position.y == doctest::Approx(153.0f));
    CHECK(s.tickCount() == 180);
}

TEST_CASE("Horizontal movement accelerates to max speed and decelerates") {
    Scene scene = floorScene();
    const Entity p = addPlayer(scene, {100, 153});
    auto sOwner = makeSession(testProject(), std::move(scene));
    GameSession& s = *sOwner;
    run(s, 2);
    run(s, 30, hold(s, {"move_right"}));
    CHECK(bodyOf(s, p).velocity.x == doctest::Approx(110.0f));
    CHECK(transformOf(s, p).position.x > 140.0f);
    CHECK_FALSE(s.scene().tryGet<Sprite>(p)); // no sprite: flipping is skipped safely

    run(s, 10); // release: deceleration brings the player to rest
    CHECK(bodyOf(s, p).velocity.x == doctest::Approx(0.0f));

    run(s, 30, hold(s, {"move_left"}));
    CHECK(bodyOf(s, p).velocity.x == doctest::Approx(-110.0f));
}

TEST_CASE("Jump height matches tuning and releasing early cuts the jump") {
    const float groundY = 153.0f;
    const float fullHeight = groundY - jumpApex(40);
    // v^2 / 2g = 300^2 / 1800 = 50 units, minus discretisation error.
    CHECK(fullHeight > 44.0f);
    CHECK(fullHeight <= 50.5f);

    const float shortHeight = groundY - jumpApex(4);
    CHECK(shortHeight < fullHeight * 0.6f);
    CHECK(shortHeight > 5.0f);
}

TEST_CASE("Coyote time allows a jump just after leaving a ledge") {
    // Ledge ends at x = 320. Walk off, then press jump a few ticks later.
    const auto jumpAfterLeaving = [](int ticksAfterLedge) {
        Scene scene = floorScene(true);
        const Entity p = addPlayer(scene, {300, 153});
        auto sOwner = makeSession(testProject(), std::move(scene));
    GameSession& s = *sOwner;
        run(s, 2);
        const InputFrame right = hold(s, {"move_right"});
        int airborneTicks = 0;
        for (int i = 0; i < 200 && airborneTicks < ticksAfterLedge; ++i) {
            s.tick(right);
            if (!bodyOf(s, p).onGround) ++airborneTicks;
        }
        s.tick(hold(s, {"move_right", "jump"}, right.held));
        return bodyOf(s, p).velocity.y < -200.0f; // a jump started
    };
    CHECK(jumpAfterLeaving(1));
    CHECK(jumpAfterLeaving(3));
    CHECK_FALSE(jumpAfterLeaving(10)); // 0.08 s coyote window = ~5 ticks
}

TEST_CASE("A jump pressed just before landing is buffered") {
    Scene scene = floorScene();
    const Entity p = addPlayer(scene, {100, 100});
    auto sOwner = makeSession(testProject(), std::move(scene));
    GameSession& s = *sOwner;
    const InputFrame jump = hold(s, {"jump"});
    // Fall until just above the floor (3 ticks of fall left).
    while (transformOf(s, p).position.y < 140.0f) s.tick({});
    CHECK_FALSE(bodyOf(s, p).onGround);
    s.tick(jump);                          // press while airborne
    for (int i = 0; i < 4; ++i) s.tick(InputFrame::fromHeld(jump.held, jump.held)); // keep holding
    CHECK(bodyOf(s, p).velocity.y < 0.0f);  // jumped right after landing
    CHECK(transformOf(s, p).position.y < 153.0f);
}

TEST_CASE("Walls stop the player") {
    Scene scene = floorScene();
    const Entity wall = scene.createEntity("Wall");
    scene.set(wall, Transform{{200, 120}});
    scene.set(wall, BoxCollider{{16, 80}, {}, false});
    const Entity p = addPlayer(scene, {150, 153});
    auto sOwner = makeSession(testProject(), std::move(scene));
    GameSession& s = *sOwner;
    run(s, 120, hold(s, {"move_right"}));
    CHECK(transformOf(s, p).position.x == doctest::Approx(192.0f - 5.0f));
    CHECK(bodyOf(s, p).hitWall);
}

TEST_CASE("Falling below the kill plane respawns the player at the spawn point") {
    Scene scene = floorScene(true);
    scene.settings().killPlaneY = 260.0f;
    const Entity p = addPlayer(scene, {300, 153});
    auto sOwner = makeSession(testProject(), std::move(scene));
    GameSession& s = *sOwner;
    bool respawned = false;
    for (int i = 0; i < 240 && !respawned; ++i) {
        s.tick(hold(s, {"move_right"}));
        for (const auto& ev : s.events()) respawned |= ev.type == GameEvent::Type::PlayerRespawned;
    }
    CHECK(respawned);
    CHECK(s.state().respawns == 1);
    CHECK(transformOf(s, p).position == Vec2{300, 153});
    CHECK(bodyOf(s, p).velocity == Vec2{});
}

TEST_CASE("Top-down movement: eight directions at the same speed, walls block, no gravity") {
    project::ProjectManifest project = testProject();
    project.settings.gameType = project::GameType::TopDown;
    project.input.actions = {{"move_left", {Key::Left}},
                             {"move_right", {Key::Right}},
                             {"move_up", {Key::Up}},
                             {"move_down", {Key::Down}}};
    Scene scene;
    const Entity wall = scene.createEntity("Wall");
    scene.set(wall, Transform{{300, 100}});
    scene.set(wall, BoxCollider{{16, 400}, {}, false});
    const Entity p = scene.createEntity("Hero");
    scene.set(p, Transform{{100, 100}});
    scene.set(p, BoxCollider{{10, 10}, {}, false});
    scene.set(p, KinematicBody{});
    scene.set(p, TopDownController{});
    scene.set(p, Player{});
    auto sOwner = makeSession(project, std::move(scene));
    GameSession& s = *sOwner;
    const float maxSpeed = TopDownController{}.maxSpeed;

    // No input: nothing falls.
    run(s, 30);
    CHECK(transformOf(s, p).position == Vec2{100, 100});

    // Straight down reaches full speed.
    run(s, 30, hold(s, {"move_down"}));
    CHECK(bodyOf(s, p).velocity.y == doctest::Approx(maxSpeed));
    CHECK(bodyOf(s, p).velocity.x == 0.0f);
    CHECK(need(s.scene().tryGet<TopDownController>(p)).facing == Vec2{0, 1});

    // Releasing stops it.
    run(s, 30);
    CHECK(bodyOf(s, p).velocity == Vec2{});

    // Diagonal speed equals straight speed.
    run(s, 30, hold(s, {"move_right", "move_up"}));
    const Vec2 v = bodyOf(s, p).velocity;
    CHECK(std::sqrt(v.x * v.x + v.y * v.y) == doctest::Approx(maxSpeed).epsilon(0.001));
    CHECK(v.x > 0.0f);
    CHECK(v.y < 0.0f);

    // The wall at x = 292..308 stops it moving right.
    run(s, 240, hold(s, {"move_right"}));
    CHECK(transformOf(s, p).position.x == doctest::Approx(292.0f - 5.0f));
    CHECK(bodyOf(s, p).hitWall);

    // Left is mirrored on the sprite like the platformer.
    s.scene().set(p, Sprite{});
    run(s, 2, hold(s, {"move_left"}));
    CHECK(need(s.scene().tryGet<Sprite>(p)).flipX);
}

TEST_CASE("Analog movement: a stick pushed part of the way walks slower") {
    {
        Scene scene = floorScene();
        const Entity p = addPlayer(scene, {100, 153});
        auto sOwner = makeSession(testProject(), std::move(scene));
        GameSession& s = *sOwner;
        run(s, 2);
        InputFrame half;
        half.setMove({0.5f, 0.0f});
        run(s, 30, half);
        CHECK(bodyOf(s, p).velocity.x == doctest::Approx(55.0f).epsilon(0.02)); // half of 110
        InputFrame full;
        full.setMove({-1.0f, 0.0f});
        run(s, 30, full);
        CHECK(bodyOf(s, p).velocity.x == doctest::Approx(-110.0f));
    }
    project::ProjectManifest project = testProject();
    project.settings.gameType = project::GameType::TopDown;
    project.input.actions = {{"move_left", {Key::Left}}, {"move_right", {Key::Right}},
                             {"move_up", {Key::Up}},     {"move_down", {Key::Down}}};
    Scene scene;
    const Entity p = scene.createEntity("Hero");
    scene.set(p, Transform{{100, 100}});
    scene.set(p, BoxCollider{{10, 10}, {}, false});
    scene.set(p, KinematicBody{});
    scene.set(p, TopDownController{});
    scene.set(p, Player{});
    auto sOwner = makeSession(project, std::move(scene));
    GameSession& s = *sOwner;
    const float maxSpeed = TopDownController{}.maxSpeed;
    // Any angle, not only eight: a little right of straight down.
    InputFrame f;
    f.setMove({0.3f, 0.6f});
    run(s, 30, f);
    const Vec2 v = bodyOf(s, p).velocity;
    const Vec2 want = f.move();
    CHECK(v.x == doctest::Approx(want.x * maxSpeed).epsilon(0.02));
    CHECK(v.y == doctest::Approx(want.y * maxSpeed).epsilon(0.02));
    const Vec2 facing = need(s.scene().tryGet<TopDownController>(p)).facing;
    CHECK(std::sqrt(facing.x * facing.x + facing.y * facing.y) == doctest::Approx(1.0f));
    CHECK(facing.x > 0.0f);
    CHECK(facing.y > facing.x);
}

TEST_CASE("Camera follows its target and stays inside the level") {
    Scene scene = floorScene(); // 640 x 192 world
    const Entity p = addPlayer(scene, {20, 153});
    const Entity cam = scene.createEntity("Camera");
    Camera camera;
    camera.follow = need(scene.tryGet<EntityInfo>(p)).id;
    scene.set(cam, camera);
    auto sOwner = makeSession(testProject(), std::move(scene)); // view 320 x 180
    GameSession& s = *sOwner;
    const auto& c = need(s.scene().tryGet<Camera>(cam));
    CHECK(c.position.x == doctest::Approx(160.0f)); // clamped at the left edge
    CHECK(c.position.y == doctest::Approx(102.0f)); // 192 - 90
    run(s, 180, hold(s, {"move_right"}));
    CHECK(c.position.x == doctest::Approx(transformOf(s, p).position.x));
    run(s, 300, hold(s, {"move_right"}));
    CHECK(c.position.x == doctest::Approx(640.0f - 160.0f)); // clamped at the right edge
}

TEST_CASE("Sprite animation advances and loops") {
    Scene scene;
    const Entity e = scene.createEntity("Coin");
    scene.set(e, Transform{});
    scene.set(e, Sprite{});
    SpriteAnimation anim;
    anim.frames = {{0, 0, 16, 16}, {16, 0, 16, 16}, {32, 0, 16, 16}};
    anim.framesPerSecond = 10;
    scene.set(e, anim);
    auto sOwner = makeSession(testProject(), std::move(scene));
    GameSession& s = *sOwner;
    run(s, 7); // 0.1167 s -> frame 1
    CHECK(need(s.scene().tryGet<Sprite>(e)).source.x == doctest::Approx(16.0f));
    run(s, 12); // 0.3167 s -> frame 3 -> wraps to 0
    CHECK(need(s.scene().tryGet<Sprite>(e)).source.x == doctest::Approx(0.0f));
}

TEST_CASE("Input actions, key bindings and frames") {
    const auto project = testProject();
    const ActionSet actions(project.input);
    CHECK(actions.size() == 3);
    CHECK(actions.find("jump") == 2);
    CHECK(actions.find("fly") == kInvalidAction);
    CHECK(actions.name(0) == "move_left");

    const KeyBindings bindings(project.input, actions);
    KeyStates keys{};
    keys[static_cast<std::size_t>(Key::Space)] = true;
    keys[static_cast<std::size_t>(Key::Left)] = true;
    CHECK(bindings.heldActions(keys) == ((1u << 0) | (1u << 2)));
    CHECK(bindings.actionsForKey(Key::Right) == (1u << 1));
    CHECK(bindings.actionsForKey(Key::Q) == 0u);

    const InputFrame f = InputFrame::fromHeld(0b101, 0b001);
    CHECK(f.isHeld(0));
    CHECK(f.isHeld(2));
    CHECK_FALSE(f.wasPressed(0));
    CHECK(f.wasPressed(2));
    CHECK_FALSE(f.isHeld(kInvalidAction));
}

TEST_CASE("Gamepad buttons follow the keyboard bindings") {
    CHECK(padButtonForKey(Key::Left) == PadButton::DPadLeft);
    CHECK(padButtonForKey(Key::D) == PadButton::DPadRight);
    CHECK(padButtonForKey(Key::Space) == PadButton::South);
    CHECK(padButtonForKey(Key::X) == PadButton::West);
    CHECK(padButtonForKey(Key::E) == PadButton::East);
    CHECK(padButtonForKey(Key::Enter) == PadButton::Start);
    CHECK_FALSE(padButtonForKey(Key::F1).has_value());

    project::ProjectManifest m = testProject();
    m.input.actions.push_back({"dash", {Key::X, Key::LeftShift}});
    const ActionSet actions(m.input);
    const KeyBindings bindings(m.input, actions);
    CHECK(bindings.actionsForPad(PadButton::DPadLeft) == (1u << 0));
    CHECK(bindings.actionsForPad(PadButton::South) == (1u << 2));
    CHECK(bindings.actionsForPad(PadButton::West) == (1u << 3));
    CHECK(bindings.actionsForPad(PadButton::LeftShoulder) == (1u << 3));
    CHECK(bindings.actionsForPad(PadButton::North) == 0u);
    PadStates pad{};
    pad[static_cast<std::size_t>(PadButton::DPadRight)] = true;
    pad[static_cast<std::size_t>(PadButton::South)] = true;
    CHECK(bindings.heldActions(pad) == ((1u << 1) | (1u << 2)));
    CHECK(std::string(padButtonName(PadButton::Start)) == "Start");
}

TEST_CASE("Touch controls: side-view layout and hit testing") {
    const ActionSet actions(testProject().input); // move_left, move_right, jump
    const TouchControls touch(actions, {320, 180}, TouchLayout{TouchStyle::DPad});
    const auto& buttons = touch.buttons();
    REQUIRE(buttons.size() == 3);
    const auto centre = [](const Rect& r) { return Vec2{r.x + r.w * 0.5f, r.y + r.h * 0.5f}; };
    const TouchButton* left = nullptr;
    const TouchButton* jump = nullptr;
    for (const auto& b : buttons) {
        if (b.actions == (1u << 0)) left = &b;
        if (b.actions == (1u << 2)) jump = &b;
        // Everything fits on the screen.
        CHECK(b.area.x >= 0.0f);
        CHECK(b.area.y >= 0.0f);
        CHECK(b.area.x + b.area.w <= 320.0f);
        CHECK(b.area.y + b.area.h <= 180.0f);
    }
    REQUIRE(left != nullptr);
    REQUIRE(jump != nullptr);
    CHECK(left->arrow);
    CHECK(jump->label == "JUMP");
    CHECK(centre(left->area).x < 160.0f); // pad on the left, buttons on the right
    CHECK(centre(jump->area).x > 160.0f);

    const Vec2 onLeft = centre(left->area);
    const Vec2 onJump = centre(jump->area);
    CHECK(touch.heldActions(std::span(&onLeft, 1)) == (1u << 0));
    CHECK(touch.heldActions(std::span(&onJump, 1)) == (1u << 2));
    const Vec2 both[] = {onLeft, onJump}; // two thumbs
    CHECK(touch.heldActions(both) == ((1u << 0) | (1u << 2)));
    const Vec2 nowhere{160, 40};
    CHECK(touch.heldActions(std::span(&nowhere, 1)) == 0u);

    CHECK(touch.hitsPause(centre(touch.pauseButton())));
    CHECK_FALSE(touch.hitsPause(onJump));
    CHECK(touch.pauseButton().y < 40.0f);
}

TEST_CASE("Touch controls: four directions and several buttons") {
    project::InputConfig input;
    input.actions = {{"move_left", {Key::Left}}, {"move_right", {Key::Right}}, {"move_up", {Key::Up}},
                     {"move_down", {Key::Down}}, {"attack", {Key::X}},        {"use_item", {Key::C}},
                     {"a3", {Key::V}},           {"a4", {Key::Q}},            {"a5", {Key::I}}};
    const ActionSet actions(input);
    const TouchControls touch(actions, {256, 224}, TouchLayout{TouchStyle::DPad});
    int arrows = 0;
    int round = 0;
    for (const auto& b : touch.buttons()) {
        arrows += b.arrow ? 1 : 0;
        round += b.round ? 1 : 0;
        if (b.actions == (1u << 5)) CHECK(b.label == "USE I"); // first five letters
    }
    CHECK(arrows == 4);
    CHECK(round == 4); // at most four action buttons
    // Between the up and right arrows, a thumb presses both (a diagonal).
    Vec2 up{};
    Vec2 right{};
    for (const auto& b : touch.buttons()) {
        if (b.actions == (1u << 2)) up = {b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f};
        if (b.actions == (1u << 1)) right = {b.area.x + b.area.w * 0.5f, b.area.y + b.area.h * 0.5f};
    }
    const Vec2 diagonal{right.x, up.y};
    CHECK(touch.heldActions(std::span(&diagonal, 1)) == ((1u << 1) | (1u << 2)));
    // Buttons never overlap each other.
    const auto& b = touch.buttons();
    for (std::size_t i = 0; i < b.size(); ++i) {
        for (std::size_t j = i + 1; j < b.size(); ++j) {
            const bool overlap = b[i].area.x < b[j].area.x + b[j].area.w && b[j].area.x < b[i].area.x + b[i].area.w &&
                                 b[i].area.y < b[j].area.y + b[j].area.h && b[j].area.y < b[i].area.y + b[i].area.h;
            CHECK_MESSAGE(!overlap, b[i].label << " overlaps " << b[j].label);
        }
    }
}

TEST_CASE("Touch controls: sized in millimetres, within the screen") {
    project::InputConfig input;
    input.actions = {{"move_left", {Key::Left}}, {"move_right", {Key::Right}}, {"move_up", {Key::Up}},
                     {"move_down", {Key::Down}}, {"jump", {Key::Z}},          {"attack", {Key::X}},
                     {"use", {Key::C}},          {"dash", {Key::V}}};
    const ActionSet actions(input);
    // A phone held sideways: about 2.8 virtual pixels per millimetre at 320 x 180.
    const TouchControls phone(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, 2.8f, 1.0f});
    const TouchButton* jump = nullptr;
    const TouchButton* attack = nullptr;
    for (const auto& b : phone.buttons()) {
        if (b.label == "JUMP") jump = &b;
        if (b.label == "ATTAC") attack = &b;
        CHECK(b.round);
        CHECK(b.area.x >= 0.0f);
        CHECK(b.area.y >= 0.0f);
        CHECK(b.area.x + b.area.w <= 320.0f);
        CHECK(b.area.y + b.area.h <= 180.0f);
    }
    REQUIRE(jump != nullptr);
    REQUIRE(attack != nullptr);
    CHECK(jump->primary);
    CHECK(jump->area.w == doctest::Approx(15.0f * 2.8f).epsilon(0.03)); // 15 mm
    CHECK(attack->area.w == doctest::Approx(12.0f * 2.8f).epsilon(0.03)); // 12 mm
    CHECK(phone.stick().shown);
    CHECK(phone.stick().radius == doctest::Approx(12.0f * 2.8f).epsilon(0.03)); // a 24 mm joystick
    // Large: bigger, but never more than a share of the screen.
    const TouchControls large(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, 2.8f, 1.25f});
    CHECK(large.buttons().front().area.w > jump->area.w);
    const TouchControls tablet(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, 1.0f, 1.0f});
    CHECK(tablet.buttons().front().area.w >= 180.0f * 0.13f - 0.5f); // a big screen: still easy to hit
    const TouchControls tiny(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, 20.0f, 1.25f});
    CHECK(tiny.buttons().front().area.w <= 180.0f * 0.28f * 1.2f + 0.5f);
    CHECK(tiny.stick().radius <= 180.0f * 0.22f * 1.2f + 0.5f);
    // On a screen where the medium size is the smallest allowed, large is still larger.
    const TouchControls lowMedium(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, 1.0f, 1.0f});
    const TouchControls lowLarge(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, 1.0f, 1.25f});
    CHECK(lowLarge.buttons().front().area.w > lowMedium.buttons().front().area.w);
    CHECK(lowLarge.stick().radius > lowMedium.stick().radius);
    for (const TouchControls* t : {&phone, &large, &tablet, &tiny}) {
        const auto& b = t->buttons();
        for (std::size_t i = 0; i < b.size(); ++i) {
            for (std::size_t j = i + 1; j < b.size(); ++j) {
                const Vec2 ci{b[i].area.x + b[i].area.w * 0.5f, b[i].area.y + b[i].area.h * 0.5f};
                const Vec2 cj{b[j].area.x + b[j].area.w * 0.5f, b[j].area.y + b[j].area.h * 0.5f};
                const float d = std::sqrt((ci.x - cj.x) * (ci.x - cj.x) + (ci.y - cj.y) * (ci.y - cj.y));
                CHECK_MESSAGE(d >= (b[i].area.w + b[j].area.w) * 0.5f, b[i].label << " overlaps " << b[j].label);
            }
            CHECK(b[i].area.x > 160.0f); // the right half: the left is the joystick's
        }
    }
}

TEST_CASE("Touch controls: the floating joystick follows the thumb") {
    const ActionSet actions(testProject().input); // move_left, move_right, jump
    TouchControls touch(actions, {320, 180}, TouchLayout{TouchStyle::FloatingStick, 2.8f, 1.0f});
    const float r = touch.stick().radius;
    CHECK_FALSE(touch.stick().active);
    CHECK_FALSE(touch.move());

    // The thumb lands in the lower left: the joystick starts there, not moving yet.
    std::vector<TouchFinger> fingers{{7, {90, 120}}};
    touch.update(fingers);
    REQUIRE(touch.stick().active);
    CHECK(touch.stick().base.x == doctest::Approx(90));
    REQUIRE(touch.move());
    CHECK(touch.move()->x == doctest::Approx(0));
    CHECK(touch.held() == 0u);

    // A small push: inside the dead zone, nothing.
    fingers[0].position = {90 + r * 0.1f, 120};
    touch.update(fingers);
    CHECK(touch.move()->x == doctest::Approx(0));
    // Half way: walking, slower than full speed, and not yet the move_right action.
    fingers[0].position = {90 + r * 0.45f, 120};
    touch.update(fingers);
    CHECK(touch.move()->x > 0.3f);
    CHECK(touch.move()->x < 0.7f);
    CHECK(touch.held() == 0u);
    // Most of the way: full speed and move_right held (for scripts that read actions).
    fingers[0].position = {90 + r * 0.85f, 120};
    touch.update(fingers);
    CHECK(touch.move()->x == doctest::Approx(1.0f));
    CHECK(touch.held() == (1u << 1));
    // Past the edge, the base follows; turning back moves left at once.
    fingers[0].position = {90 + r * 2.0f, 120};
    touch.update(fingers);
    CHECK(touch.stick().base.x == doctest::Approx(90 + r));
    fingers[0].position = {90 + r * 0.2f, 120};
    touch.update(fingers);
    CHECK(touch.move()->x < -0.9f);
    CHECK(touch.held() == (1u << 0));
    // Never longer than 1, diagonals included.
    fingers[0].position = {touch.stick().base.x + r * 3.0f, 120 - r * 3.0f};
    touch.update(fingers);
    const Vec2 m = *touch.move();
    CHECK(m.x * m.x + m.y * m.y <= 1.0001f);

    // A second thumb on JUMP while steering.
    const TouchButton& jump = touch.buttons().front();
    fingers.push_back({8, {jump.area.x + jump.area.w * 0.5f, jump.area.y + jump.area.h * 0.5f}});
    touch.update(fingers);
    CHECK((touch.held() & (1u << 2)) != 0u);
    CHECK(touch.newlyPressed() == (1u << 2));
    touch.update(fingers);
    CHECK(touch.newlyPressed() == 0u); // only once

    // Lifting the steering thumb: the joystick rests, the jump stays held.
    fingers.erase(fingers.begin());
    touch.update(fingers);
    CHECK_FALSE(touch.stick().active);
    CHECK_FALSE(touch.move());
    CHECK(touch.held() == (1u << 2));

    // A finger landing on the right half, or sliding into the zone, does not take it.
    fingers = {{9, {250, 60}}};
    touch.update(fingers);
    fingers[0].position = {60, 140};
    touch.update(fingers);
    CHECK_FALSE(touch.stick().active);
    // A thumb landing on the border left of the game (a phone wider than the
    // game) takes it too.
    // It is drawn inside the game, and landing is not a push; sliding right is.
    fingers = {{11, {-30, 150}}};
    touch.update(fingers);
    CHECK(touch.stick().active);
    CHECK(touch.stick().base.x >= r * 0.6f - 0.01f);
    CHECK(touch.move()->x == doctest::Approx(0));
    fingers[0].position = {-30 + r * 0.9f, 150};
    touch.update(fingers);
    CHECK(touch.move()->x == doctest::Approx(1.0f));
    CHECK(touch.stick().knob.x == doctest::Approx(touch.stick().base.x + r * 0.9f));
    fingers.clear();
    touch.update(fingers);
    // Nor does one landing on a game's own button there.
    fingers = {{10, {40, 150}}};
    touch.update(fingers, [](Vec2 p) { return p.x < 50; });
    CHECK_FALSE(touch.stick().active);
}

TEST_CASE("Touch controls: the fixed joystick stays in its place") {
    project::InputConfig input;
    input.actions = {{"move_left", {Key::Left}}, {"move_right", {Key::Right}}, {"move_up", {Key::Up}},
                     {"move_down", {Key::Down}}, {"attack", {Key::X}}};
    const ActionSet actions(input);
    TouchControls touch(actions, {320, 180}, TouchLayout{TouchStyle::FixedStick, 2.8f, 1.0f});
    const auto rest = touch.stick();
    REQUIRE(rest.shown);
    // Far from it: nothing.
    std::vector<TouchFinger> fingers{{1, {150, 60}}};
    touch.update(fingers);
    CHECK_FALSE(touch.stick().active);
    // On it, pushed up and to the left: a diagonal, both actions.
    fingers = {{2, {rest.base.x - rest.radius * 0.7f, rest.base.y - rest.radius * 0.7f}}};
    touch.update(fingers);
    REQUIRE(touch.stick().active);
    CHECK(touch.stick().base.x == doctest::Approx(rest.base.x));
    CHECK(touch.held() == ((1u << 0) | (1u << 2)));
    const Vec2 m = *touch.move();
    CHECK(m.x == doctest::Approx(m.y));
    CHECK(m.x < -0.6f);
    // Pulled far: the base does not move.
    fingers[0].position = {rest.base.x + rest.radius * 3.0f, rest.base.y};
    touch.update(fingers);
    CHECK(touch.stick().base.x == doctest::Approx(rest.base.x));
    CHECK(touch.stick().knob.x == doctest::Approx(rest.base.x + rest.radius));
    CHECK(touch.held() == (1u << 1));
}

TEST_CASE("Analog movement: clamped, rounded and read like the keys") {
    InputFrame f;
    CHECK_FALSE(f.hasMove());
    f.setMove({0.5f, 0.0f});
    CHECK(f.moveX == 64);
    CHECK(f.move().x == doctest::Approx(0.5f).epsilon(0.01));
    f.setMove({3.0f, 4.0f}); // too long: shortened to 1
    const Vec2 v = f.move();
    CHECK(v.x * v.x + v.y * v.y <= 1.0f + 1e-4f);
    CHECK(v.x == doctest::Approx(0.6f).epsilon(0.02));
    f.setMove({0.05f, 0.0f}, 0.1f); // inside the dead zone
    CHECK_FALSE(f.hasMove());
    f.moveX = 127; // a hostile client: both at the maximum
    f.moveY = -128;
    f.clampMove();
    CHECK(int(f.moveX) * f.moveX + int(f.moveY) * f.moveY <= 127 * 127);
    const ActionSet actions(testProject().input);
    InputFrame keys;
    keys.held = 1u << 1; // move_right
    CHECK(moveVector(keys, actions).x == doctest::Approx(1.0f));
    InputFrame stick;
    stick.setMove({-0.25f, 0.0f});
    CHECK(moveVector(stick, actions).x == doctest::Approx(-0.25f).epsilon(0.02));
}

TEST_CASE("Leaderboards in memory keep each player's best and rank ties") {
    project::LeaderboardDef most{"coins", "Coins", project::LeaderboardOrder::Highest, project::ScoreFormat::Number};
    project::LeaderboardDef fastest{"time", "Time", project::LeaderboardOrder::Lowest, project::ScoreFormat::Time};
    MemoryLeaderboardStore store;
    CHECK(store.submit(most, "1", "Ada", 5));
    CHECK_FALSE(store.submit(most, "1", "Ada", 3)); // not better
    CHECK(store.submit(most, "1", "Ada", 9));
    CHECK(store.submit(most, "2", "Bob", 7));
    CHECK(store.submit(most, "3", "Cy", 7));
    const auto top = store.top(most, 10);
    REQUIRE(top.size() == 3);
    CHECK(top[0].name == "Ada");
    CHECK(top[0].rank == 1);
    CHECK(top[1].name == "Bob"); // reached 7 first
    CHECK(top[1].rank == 2);
    CHECK(top[2].rank == 2);     // a tie shares the place
    CHECK(store.top(most, 1).size() == 1);
    CHECK(store.entry(most, "3")->rank == 2);
    CHECK_FALSE(store.entry(most, "4").has_value());

    CHECK(store.submit(fastest, "1", "Ada", 20.5));
    CHECK(store.submit(fastest, "1", "Ada", 18.0)); // lower is better
    CHECK_FALSE(store.submit(fastest, "1", "Ada", 19.0));
    CHECK(store.entry(fastest, "1")->score == doctest::Approx(18.0));
    // A copy refreshed from the platform: the platform's rank counts outside the copy's scores.
    store.set(fastest, "9", "Zed", 99.0, 250);
    CHECK(store.entry(fastest, "9")->rank == 250);
    store.set(fastest, "1", "Ada", 25.0); // older than the local best: kept
    CHECK(store.entry(fastest, "1")->score == doctest::Approx(18.0));
}

TEST_CASE("Input scripts parse and play back with press edges") {
    const ActionSet actions(testProject().input);
    auto script = InputScript::parse("# comment\n2 move_right\n\n1 move_right+jump # trailing\n1 -\n", actions);
    REQUIRE(script.ok());
    CHECK(script->totalTicks() == 4);
    InputScriptPlayer player(std::move(script.value()));
    const InputFrame a = player.next();
    CHECK(a.isHeld(1));
    CHECK(a.wasPressed(1));
    const InputFrame b = player.next();
    CHECK(b.isHeld(1));
    CHECK_FALSE(b.wasPressed(1));
    const InputFrame c = player.next();
    CHECK(c.wasPressed(2));
    const InputFrame d = player.next();
    CHECK(d.held == 0u);
    CHECK(player.finished());

    CHECK_FALSE(InputScript::parse("x move_right", actions).ok());
    CHECK_FALSE(InputScript::parse("0 move_right", actions).ok());
    CHECK_FALSE(InputScript::parse("3 fly", actions).ok());
    CHECK_FALSE(InputScript::parse("3 move_right jump", actions).ok());
    CHECK_FALSE(InputScript::parse("3", actions).ok());
}

TEST_CASE("Example level: scripted playthrough completes the level, deterministically") {
    DirectoryFileSystem fs(kExampleDir);
    auto game = loadGame(fs);
    REQUIRE_MESSAGE(game.ok(), (game.ok() ? "" : game.error().message));
    auto scriptText = fs.readText("tests/full_run.input");
    REQUIRE(scriptText.ok());

    const auto play = [&]() {
        auto created = startSession(game.value());
        REQUIRE_MESSAGE(created.ok(), (created.ok() ? "" : created.error().message));
        GameSession& session = *created.value();
        auto script = InputScript::parse(scriptText.value(), session.actions());
        REQUIRE(script.ok());
        InputScriptPlayer player(std::move(script.value()));
        while (!player.finished()) session.tick(player.next());
        const Entity p = session.player();
        return std::tuple{session.state().levelComplete, session.state().score, session.state().respawns,
                          session.state().scriptErrors, need(session.scene().tryGet<Transform>(p)).position,
                          session.tickCount()};
    };
    const auto first = play();
    const auto second = play();
    CHECK(std::get<0>(first));
    CHECK(std::get<1>(first) == 14);
    CHECK(std::get<2>(first) == 0);
    CHECK(std::get<3>(first) == 0);
    // Same input, same result, bit for bit: required for replays and server reconciliation.
    CHECK(std::get<4>(first).x == std::get<4>(second).x);
    CHECK(std::get<4>(first).y == std::get<4>(second).y);
    CHECK(std::get<5>(first) == std::get<5>(second));
}
