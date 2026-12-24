// The SDL platform with real SDL and no display (the "dummy" video driver):
// gamepads through SDL's virtual joysticks (connecting, sticks, buttons,
// rumble), fingers with ids, and the screen's density.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest.h>

#include "px/core/Crash.hpp"
#include "px/core/Log.hpp"
#include "px/core/Version.hpp"
#include "px/platform_sdl/SdlPlatform.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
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

TEST_CASE("SDL platform: a phone's shape with a notch; Expand; touches land in game pixels") {
    WindowSettings settings;
    settings.title = "test";
    settings.virtualResolution = {320, 180};
    settings.windowSize = Vec2i{844, 390};               // an iPhone held sideways, in points
    settings.safeArea = SafeInsets{47.0f, 0.0f, 47.0f, 21.0f}; // the notch and the home bar
    settings.vsync = false;
    auto made = SdlPlatform::create(settings);
    REQUIRE(made.ok());
    auto& platform = *made.value();
    // Bars: the game at 2x, centred in the safe area (750 x 369 at 47,0).
    CHECK(platform.screenSize() == Vec2i{320, 180});
    CHECK(platform.gameScale() == doctest::Approx(2.0f));
    const Rect area = platform.gameArea();
    CHECK(area.x >= 47.0f);
    CHECK(area.x + area.w <= 844.0f - 47.0f);
    CHECK(area.y + area.h <= 390.0f - 21.0f);
    // The safe area in window units (the launcher keeps inside it).
    const Rect safe = platform.safeWindowArea();
    CHECK(safe.x == doctest::Approx(47.0f));
    CHECK(safe.y == doctest::Approx(0.0f));
    CHECK(safe.w == doctest::Approx(750.0f));
    CHECK(safe.h == doctest::Approx(369.0f));
    // A finger at the game's top-left corner is at (0, 0) in game pixels.
    SDL_Event e{};
    e.type = SDL_EVENT_FINGER_DOWN;
    e.tfinger.fingerID = 5;
    e.tfinger.windowID = SDL_GetWindowID(platform.sdlWindow());
    e.tfinger.x = (area.x + 1.0f) / 844.0f;
    e.tfinger.y = (area.y + 1.0f) / 390.0f;
    platform.processEvent(e);
    REQUIRE(platform.fingers().size() == 1);
    CHECK(platform.fingers()[0].position.x == doctest::Approx(0.5f).epsilon(0.5));
    CHECK(platform.fingers()[0].position.y == doctest::Approx(0.5f).epsilon(0.5));
    const Vec2 back = platform.screenPoint({160, 90}); // the middle of the game, in window pixels
    CHECK(back.x == doctest::Approx(area.x + area.w * 0.5f).epsilon(0.01));

    // Expand: the same window shows 375 x 180 of the game.
    WindowSettings wide = settings;
    wide.expand = true;
    const int before = platform.screenChanges();
    platform.reconfigure(wide);
    CHECK(platform.screenSize() == Vec2i{375, 180});
    CHECK(platform.screenChanges() > before);
    CHECK(platform.gameArea().w == doctest::Approx(750.0f));
    // The launcher draws in window pixels: no scale, no clipping.
    platform.useWindowPixels();
    SDL_Rect viewport{};
    SDL_GetRenderViewport(platform.sdlRenderer(), &viewport);
    CHECK(viewport.w == 844);
}

TEST_CASE("SDL platform: the player's text drawn larger stays crisp; a phone tried on a computer") {
    auto platform = makePlatform();
    auto& r = platform->renderer();
    r.beginFrame(Color{0, 0, 0, 255});
    // An "I" at three times its size: its stroke three screen pixels per font pixel.
    r.drawDebugTextScaled({10, 10}, "I", Color{255, 255, 255, 255}, 3.0f);
    SDL_Surface* shot = SDL_RenderReadPixels(platform->sdlRenderer(), nullptr);
    REQUIRE(shot != nullptr);
    SDL_Surface* rgba = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(shot);
    REQUIRE(rgba != nullptr);
    // The window is drawn at 2x: game pixels (10..34) are screen pixels (20..68).
    int lit = 0;
    int minX = 1 << 20;
    int maxX = -1;
    int minY = 1 << 20;
    int maxY = -1;
    for (int y = 0; y < rgba->h; ++y) {
        const auto* row = static_cast<const Uint8*>(rgba->pixels) + y * rgba->pitch;
        for (int x = 0; x < rgba->w; ++x) {
            if (row[x * 4] > 128) {
                ++lit;
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }
    }
    SDL_DestroySurface(rgba);
    CHECK(lit > 0);
    CHECK(minX >= 20);
    CHECK(maxX < 68);
    CHECK(minY >= 20);
    CHECK(maxY < 68);
    CHECK(maxY - minY + 1 > 24); // taller than the font's own 8 pixels at 2x (16)
    CHECK((maxY - minY + 1) % 6 == 0); // whole font pixels of 6 screen pixels
    r.endFrame();

    // --device: a phone's density and kind on a computer.
    WindowSettings phone;
    phone.title = "phone";
    phone.virtualResolution = {320, 180};
    phone.windowSize = Vec2i{852, 393};
    phone.pointsPerInch = 460.0f / 3.0f;
    phone.handheld = true;
    phone.vsync = false;
    platform->reconfigure(phone);
    CHECK(platform->handheld());
    CHECK(platform->outputPixelsPerMm() == doctest::Approx(460.0f / 3.0f / 25.4f).epsilon(0.01));
    CHECK(platform->displayScale() >= 1.0f);
}

TEST_CASE("SDL platform: a smooth picture drawn at an eighth of its size comes from its smaller copy") {
    // 64 x 64, one white column in every eight: drawn an eighth of its size,
    // every screen pixel covers eight columns, one of them white, so it
    // should be an eighth as bright. Without the smaller copies (mipmaps),
    // smooth filtering reads only two black columns there and it is black.
    assets::Image stripes;
    stripes.width = 64;
    stripes.height = 64;
    stripes.pixels.resize(64 * 64 * 4);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            Uint8* p = &stripes.pixels[static_cast<std::size_t>((y * 64 + x) * 4)];
            p[0] = p[1] = p[2] = x % 8 == 0 ? 255 : 0;
            p[3] = 255;
        }
    }
    auto platform = makePlatform(); // the game at 2x: 4 x 4 game pixels are 8 x 8 window pixels
    auto& r = platform->renderer();
    const auto drawn = [&](assets::TextureFilter filter) {
        const render::TextureHandle texture = r.createTexture(stripes, filter);
        REQUIRE(texture != render::kNoTexture);
        r.beginFrame(Color{0, 0, 0, 255});
        render::SpriteDraw draw;
        draw.texture = texture;
        draw.dest = {10, 10, 4, 4};
        r.drawSprite(draw);
        SDL_Surface* shot = SDL_RenderReadPixels(platform->sdlRenderer(), nullptr);
        REQUIRE(shot != nullptr);
        SDL_Surface* rgba = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(shot);
        REQUIRE(rgba != nullptr);
        std::vector<int> values;
        for (int y = 20; y < 28; ++y) {
            const auto* row = static_cast<const Uint8*>(rgba->pixels) + y * rgba->pitch;
            for (int x = 20; x < 28; ++x)
                values.push_back(row[x * 4]);
        }
        SDL_DestroySurface(rgba);
        r.endFrame();
        r.destroyTexture(texture);
        return values;
    };
    for (const int v : drawn(assets::TextureFilter::Linear)) {
        CHECK(v >= 26);
        CHECK(v <= 38); // 255 / 8 = 32
    }
    // Pixel art is drawn as before: every pixel black or white, no copies.
    for (const int v : drawn(assets::TextureFilter::Nearest))
        CHECK((v == 0 || v == 255));
}

int main(int argc, char** argv) {
    px::reportCrashesOnConsole();
    px::log::setMinLevel(px::log::Level::Warn);
    doctest::Context context;
    context.applyCommandLine(argc, argv);
    return context.run();
}

TEST_CASE("SDL platform: the renderer setting's names; asking for the GPU renderer where it cannot run") {
    using px::platform::RendererChoice;
    for (const RendererChoice c : {RendererChoice::Automatic, RendererChoice::Gpu, RendererChoice::Classic}) {
        CHECK(px::platform::rendererChoiceFromName(px::platform::rendererChoiceName(c)) == c);
    }
    CHECK(px::platform::rendererChoiceFromName("automatic") == RendererChoice::Automatic);
    CHECK_FALSE(px::platform::rendererChoiceFromName("opengl"));

    // SDL's dummy video driver has no Vulkan: asked for the GPU renderer, the
    // window still opens, drawn by the classic renderer, and says why.
    WindowSettings settings;
    settings.title = "test";
    settings.virtualResolution = {320, 180};
    settings.vsync = false;
    settings.renderer = RendererChoice::Gpu;
    auto platform = SdlPlatform::create(settings);
    REQUIRE(platform.ok());
    auto& window = platform.value()->windowRenderer();
    if (window.gpu()) {
        // A GPU device was found after all: it draws off the screen (no swap chain on "dummy").
        CHECK(platform.value()->gpuRenderer() != nullptr);
    } else {
        CHECK(window.name().starts_with("classic"));
        CHECK_FALSE(platform.value()->gpuUnavailable().empty());
    }
    window.beginFrame(Color{10, 20, 30, 255});
    window.fillRect({0, 0, 8, 8}, Color{255, 0, 0, 255});
    SDL_Surface* shot = window.readPixels();
    REQUIRE(shot != nullptr);
    SDL_Surface* rgba = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(shot);
    REQUIRE(rgba != nullptr);
    const auto* pixel = static_cast<const Uint8*>(rgba->pixels);
    CHECK(pixel[0] == 255);
    CHECK(pixel[1] == 0);
    SDL_DestroySurface(rgba);
    window.endFrame();
}

TEST_CASE("SDL platform: where Automatic keeps the classic renderer by itself") {
    CHECK(automaticKeepsClassic(false, 0).empty());  // computers and iPhones try the GPU renderer
    CHECK(automaticKeepsClassic(false, 29).empty()); // Android 10
    CHECK(automaticKeepsClassic(false, 35).empty());
    CHECK(automaticKeepsClassic(false, 28).find("Android 9 ") != std::string::npos);
    CHECK(automaticKeepsClassic(false, 24).find("Android 7.0") != std::string::npos);
    CHECK(automaticKeepsClassic(true, 0).find("browsers") != std::string::npos);
}

TEST_CASE("SDL platform: a GPU renderer that stopped the app is not tried again until an update") {
    const auto folder = std::filesystem::temp_directory_path() / "px-gpu-start-test";
    std::filesystem::create_directories(folder);
    const auto file = folder / "gpu-start.txt";
    std::filesystem::remove(file);
    CHECK_FALSE(gpuStoppedTheApp(file, version::string));
    CHECK_FALSE(gpuStoppedTheApp({}, version::string));

    WindowSettings settings;
    settings.title = "test";
    settings.virtualResolution = {320, 180};
    settings.vsync = false;
    settings.gpuStartFile = file;

    // Left behind by a start of this version that never showed 30 frames: the classic renderer, and why.
    REQUIRE(SDL_SaveFile(file.string().c_str(), version::string, std::strlen(version::string)));
    CHECK(gpuStoppedTheApp(file, version::string));
    for (const RendererChoice choice : {RendererChoice::Automatic, RendererChoice::Gpu}) {
        settings.renderer = choice;
        auto platform = SdlPlatform::create(settings);
        REQUIRE(platform.ok());
        CHECK(platform.value()->gpuRenderer() == nullptr);
        CHECK(platform.value()->gpuUnavailable().find("stopped the app") != std::string::npos);
    }
    CHECK(std::filesystem::exists(file)); // kept: not tried again in this version

    // From another version (an update): tried again. Here it cannot run (no
    // window it can show on), says so, and the file goes: nothing stopped the app.
    const std::string older = "0.0.1\n";
    REQUIRE(SDL_SaveFile(file.string().c_str(), older.data(), older.size()));
    CHECK_FALSE(gpuStoppedTheApp(file, version::string));
    settings.renderer = RendererChoice::Automatic;
    {
        auto platform = SdlPlatform::create(settings);
        REQUIRE(platform.ok());
        CHECK(platform.value()->gpuUnavailable().find("stopped the app") == std::string::npos);
        for (int i = 0; i < 30; ++i) platform.value()->frameShown();
    }
    CHECK_FALSE(std::filesystem::exists(file));
    std::filesystem::remove_all(folder);
}
