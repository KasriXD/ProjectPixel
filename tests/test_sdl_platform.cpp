// The SDL platform with real SDL and no display (the "dummy" video driver):
// gamepads through SDL's virtual joysticks (connecting, sticks, buttons,
// rumble), fingers with ids, and the screen's density.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest.h>

#include "px/core/Log.hpp"
#include "px/platform_sdl/SdlPlatform.hpp"

#include <SDL3/SDL.h>

#include <cmath>
#include <memory>

using namespace px;
using namespace px::platform;

namespace {

struct Rumble {
    int calls = 0;
    Uint16 low = 0;
    Uint16 high = 0;
};

bool SDLCALL rumble(void* userdata, Uint16 low, Uint16 high) {
    auto* r = static_cast<Rumble*>(userdata);
    ++r->calls;
    r->low = low;
    r->high = high;
    return true;
}

void pump(SdlPlatform& platform) {
    SDL_UpdateJoysticks();
    SDL_Event e;
    while (SDL_PollEvent(&e)) platform.processEvent(e);
}

std::unique_ptr<SdlPlatform> makePlatform() {
    WindowSettings settings;
    settings.title = "test";
    settings.virtualResolution = {320, 180};
    settings.windowScale = 2;
    settings.vsync = false;
    auto platform = SdlPlatform::create(settings);
    REQUIRE(platform.ok());
    return std::move(platform.value());
}

} // namespace

TEST_CASE("SDL platform: a gamepad's stick, buttons, rumble, coming and going") {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    auto platform = makePlatform();
    pump(*platform);
    CHECK(platform->gamepadCount() == 0);
    CHECK_FALSE(platform->padStick());
    CHECK(platform->lastPadUse() < 0.0);

    Rumble felt;
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "Test Pad";
    desc.userdata = &felt;
    desc.Rumble = rumble;
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    REQUIRE(id != 0);
    SDL_Joystick* joystick = SDL_OpenJoystick(id);
    REQUIRE(joystick != nullptr);
    pump(*platform);
    REQUIRE(platform->gamepadCount() == 1);
    const auto added = platform->takePadChanges();
    REQUIRE(added.size() == 1);
    CHECK(added[0].connected);
    CHECK(platform->takePadChanges().empty());

    // A stick resting a little off centre: nothing.
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 3000);
    pump(*platform);
    CHECK_FALSE(platform->padStick());
    // Half way: about half speed, not yet the D-pad.
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 16000);
    pump(*platform);
    REQUIRE(platform->padStick());
    CHECK(platform->padStick()->x == doctest::Approx((16000.0f / 32767.0f - 0.18f) / (0.92f - 0.18f)).epsilon(0.02));
    CHECK(platform->padStick()->y == doctest::Approx(0.0f));
    CHECK(platform->padDown()[static_cast<std::size_t>(PadButton::DPadRight)]);
    // All the way, up and right: never longer than 1.
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, -32768);
    pump(*platform);
    REQUIRE(platform->padStick());
    const Vec2 v = *platform->padStick();
    CHECK(v.x * v.x + v.y * v.y <= 1.0001f);
    CHECK(v.x == doctest::Approx(-v.y).epsilon(0.01));
    CHECK(platform->lastPadUse() >= 0.0);

    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    pump(*platform);
    CHECK(platform->padDown()[static_cast<std::size_t>(PadButton::South)]);
    CHECK(platform->padPressed()[static_cast<std::size_t>(PadButton::South)]);

    // Rumble: both motors, the heavy one a little softer.
    CHECK(platform->canVibrate());
    CHECK(platform->vibrate(0.5f, 0.1f));
    CHECK(felt.calls >= 1);
    CHECK(felt.high == 32768);
    CHECK(felt.low == 32768 * 3 / 4);
    CHECK_FALSE(platform->vibrate(0.0f, 0.1f)); // nothing to feel

    SDL_CloseJoystick(joystick);
    SDL_DetachVirtualJoystick(id);
    pump(*platform);
    CHECK(platform->gamepadCount() == 0);
    const auto removed = platform->takePadChanges();
    REQUIRE(removed.size() == 1);
    CHECK_FALSE(removed[0].connected);
    CHECK_FALSE(platform->padStick());
}

TEST_CASE("SDL platform: fingers keep their ids; the screen's density") {
    auto platform = makePlatform();
    pump(*platform);
    const auto finger = [&](SDL_EventType type, SDL_FingerID id, float x, float y) {
        SDL_Event e{};
        e.type = type;
        e.tfinger.fingerID = id;
        e.tfinger.windowID = SDL_GetWindowID(platform->sdlWindow());
        e.tfinger.x = x; // 0..1 across the window
        e.tfinger.y = y;
        platform->processEvent(e);
    };
    finger(SDL_EVENT_FINGER_DOWN, 11, 0.25f, 0.5f);
    finger(SDL_EVENT_FINGER_DOWN, 12, 0.75f, 0.5f);
    auto fingers = platform->fingers();
    REQUIRE(fingers.size() == 2);
    CHECK(fingers[0].id == 11);
    CHECK(fingers[0].position.x == doctest::Approx(80.0f).epsilon(0.02)); // the game's virtual pixels
    CHECK(fingers[1].position.x == doctest::Approx(240.0f).epsilon(0.02));
    CHECK(platform->lastTouchUse() >= 0.0);
    CHECK(platform->taps().size() == 2);
    finger(SDL_EVENT_FINGER_MOTION, 11, 0.3f, 0.5f);
    finger(SDL_EVENT_FINGER_UP, 12, 0.75f, 0.5f);
    fingers = platform->fingers();
    REQUIRE(fingers.size() == 1);
    CHECK(fingers[0].id == 11);
    CHECK(fingers[0].position.x == doctest::Approx(96.0f).epsilon(0.02));

    // The display's scale: a plausible number of virtual pixels per millimetre
    // (96 dots per inch at scale 1, the game drawn twice its size: about 1.9).
    const float perMm = platform->virtualPixelsPerMm();
    MESSAGE("virtual pixels per mm: " << perMm);
    CHECK(perMm > 0.3f);
    CHECK(perMm < 20.0f);
}

int main(int argc, char** argv) {
    px::log::setMinLevel(px::log::Level::Warn);
    doctest::Context context;
    context.applyCommandLine(argc, argv);
    return context.run();
}
