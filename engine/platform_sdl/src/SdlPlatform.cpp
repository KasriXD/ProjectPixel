#include "px/platform_sdl/SdlPlatform.hpp"

#include "px/platform_sdl/SdlKeys.hpp"

#include "px/core/Log.hpp"
#include "px/core/Version.hpp"

#include <SDL3/SDL.h>

#include "px/render/Presentation.hpp"
#include "px/render/ScreenEffects.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#if defined(__ANDROID__)
#include <jni.h>
#endif

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__APPLE__) && TARGET_OS_IOS
extern "C" bool px_ios_vibrate(float strength, float seconds); // IosHaptics.mm
extern "C" bool px_ios_can_vibrate();
extern "C" void px_ios_update_orientation(void* uiWindow, int orientation); // IosHaptics.mm
#endif

namespace px::platform {

const char* rendererChoiceName(RendererChoice choice) {
    switch (choice) {
        case RendererChoice::Gpu:
            return "gpu";
        case RendererChoice::Classic:
            return "classic";
        case RendererChoice::Automatic:
            break;
    }
    return "auto";
}

std::optional<RendererChoice> rendererChoiceFromName(std::string_view name) {
    if (name == "auto" || name == "automatic") return RendererChoice::Automatic;
    if (name == "gpu") return RendererChoice::Gpu;
    if (name == "classic") return RendererChoice::Classic;
    return std::nullopt;
}

std::string automaticKeepsClassic(bool browser, int androidApiLevel) {
    if (browser) {
        return "browsers have no Vulkan, Direct3D 12 or Metal (SDL's GPU interface reaches neither WebGL nor WebGPU)";
    }
    if (androidApiLevel > 0 && androidApiLevel < kFirstAndroidForGpu) {
        // API levels 24 to 28: Android 7.0, 7.1, 8.0, 8.1 and 9.
        static constexpr const char* kNames[] = {"7.0", "7.1", "8.0", "8.1", "9"};
        const int index = androidApiLevel - 24;
        const std::string name = index >= 0 && index < 5 ? kNames[index] : std::to_string(androidApiLevel);
        return std::format("Android {} is older than Android 10, and its phones' Vulkan drivers are often "
                           "unreliable (choose GPU in the menu to try it)",
                           name);
    }
    return {};
}

bool gpuStoppedTheApp(const std::filesystem::path& file, std::string_view version) {
    if (file.empty()) return false;
    std::size_t size = 0;
    void* data = SDL_LoadFile(file.string().c_str(), &size);
    if (data == nullptr) return false;
    const std::string_view text(static_cast<const char*>(data), size);
    // The version that was starting; an update tries the GPU renderer again.
    const bool same = text.substr(0, text.find('\n')) == version;
    SDL_free(data);
    return same;
}

namespace {
constexpr int kFramesToTrustGpu = 30;

void writeGpuStartFile(const std::filesystem::path& file) {
    if (file.empty()) return;
    const std::string text = std::string(version::string) + "\n";
    if (!SDL_SaveFile(file.string().c_str(), text.data(), text.size())) {
        log::debug("Could not write {}: {}", file.string(), SDL_GetError());
    }
}

void removeGpuStartFile(const std::filesystem::path& file) {
    if (file.empty()) return;
    std::error_code ec;
    std::filesystem::remove(file, ec);
}

#if defined(SDL_PLATFORM_EMSCRIPTEN)
constexpr bool kBrowser = true;
#else
constexpr bool kBrowser = false;
#endif
int androidApiLevel() {
#if defined(SDL_PLATFORM_ANDROID)
    return SDL_GetAndroidSDKVersion();
#else
    return 0;
#endif
}
} // namespace

Result<std::unique_ptr<SdlPlatform>> SdlPlatform::create(const WindowSettings& settings) {
    SDL_SetAppMetadata(version::productName, version::string, "dev.px.player");
    // Android's back button reaches the game (it opens the menu) instead of
    // closing the app.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        return makeError(ErrorCode::Unsupported, "Could not initialise SDL video: {}", SDL_GetError());
    }
    // After video init: set earlier, SDL registers its mouse touch device
    // before the touch subsystem starts, which then forgets it.
    if (settings.mouseAsTouch) SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "1");
    // Gamepads are optional: no pad support on a platform is not an error.
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) log::debug("No gamepad support: {}", SDL_GetError());

    std::unique_ptr<SdlPlatform> platform(new SdlPlatform());
    const int width = settings.windowSize ? settings.windowSize->x : settings.virtualResolution.x * settings.windowScale;
    const int height = settings.windowSize ? settings.windowSize->y : settings.virtualResolution.y * settings.windowScale;
#if defined(SDL_PLATFORM_IOS)
    // Held sideways at first; the launcher and each game then ask for their own way
    // (setOrientation). Info.plist allows every way, SDL keeps to this hint.
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
#endif
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    // Phones and tablets: full screen, held the way the game is shaped (a
    // fixed window makes SDL keep the orientation the app declares).
    const SDL_WindowFlags flags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#else
    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#endif
    // The classic renderer by name (the picture checks on phones), else SDL's choice.
    if (!settings.renderDriver.empty()) SDL_SetHint(SDL_HINT_RENDER_DRIVER, settings.renderDriver.c_str());
    // Where the GPU renderer is not tried, why (docs/gpu-renderer.md#which-one-is-used).
    if (settings.renderer == RendererChoice::Automatic) {
        platform->m_gpuWhy = automaticKeepsClassic(kBrowser, androidApiLevel());
    }
    if (settings.renderer != RendererChoice::Classic && platform->m_gpuWhy.empty() &&
        gpuStoppedTheApp(settings.gpuStartFile, version::string)) {
        platform->m_gpuWhy = "it stopped the app the last time it started (it is tried again after an update, or "
                             "when the renderer setting is changed)";
    }
    const bool wantGpu = settings.renderer != RendererChoice::Classic && platform->m_gpuWhy.empty();
    if (!wantGpu) {
        if (!SDL_CreateWindowAndRenderer(settings.title.c_str(), width, height, flags, &platform->m_window,
                                         &platform->m_renderer)) {
            return makeError(ErrorCode::Unsupported, "Could not create a window and renderer: {}", SDL_GetError());
        }
    } else {
        platform->m_window = SDL_CreateWindow(settings.title.c_str(), width, height, flags);
        if (platform->m_window == nullptr) {
            return makeError(ErrorCode::Unsupported, "Could not create a window: {}", SDL_GetError());
        }
        // Kept until the GPU renderer has shown 30 frames: if it stops the
        // app before that, the next start uses the classic renderer.
        writeGpuStartFile(settings.gpuStartFile);
        platform->startGpu(settings.renderer == RendererChoice::Gpu);
        if (platform->m_gpu) {
            platform->m_gpuStartFile = settings.gpuStartFile;
        } else {
            removeGpuStartFile(settings.gpuStartFile); // it could not run, and said so: nothing stopped
        }
        if (platform->m_renderer == nullptr) {
            // The classic renderer, where the GPU renderer cannot run.
            platform->m_renderer = SDL_CreateRenderer(platform->m_window, nullptr);
            if (platform->m_renderer == nullptr) {
                return makeError(ErrorCode::Unsupported, "Could not create a renderer: {}", SDL_GetError());
            }
        }
    }
    if (settings.position) SDL_SetWindowPosition(platform->m_window, settings.position->x, settings.position->y);
    if (!SDL_SetRenderVSync(platform->m_renderer, settings.vsync ? 1 : 0)) {
        log::debug("VSync setting not supported by this renderer: {}", SDL_GetError());
    }
    platform->m_renderer2d = std::make_unique<SdlRenderer2D>(platform->m_renderer);
    platform->m_active = platform->m_gpu ? static_cast<WindowRenderer*>(platform->m_gpu.get())
                                         : static_cast<WindowRenderer*>(platform->m_renderer2d.get());
    // The game draws at its own resolution, scaled into the window's safe area.
    platform->m_base = settings.virtualResolution;
    platform->m_virtual = settings.virtualResolution;
    platform->m_presentation = settings.presentation;
    platform->m_expand = settings.expand;
    platform->m_safeOverride = settings.safeArea;
    platform->m_pointsPerInch = settings.pointsPerInch;
    platform->m_handheld = settings.handheld;
    platform->m_presenting = true;
    platform->applyPresentation();
    log::info("Window {}x{} ({})", width, height, platform->description());
    if (platform->m_gpuWhy.empty()) {
        log::info("Renderer: {}", platform->m_active->name());
    } else if (!wantGpu) {
        log::info("Renderer: {}; the GPU renderer is not used here: {}", platform->m_active->name(),
                  platform->m_gpuWhy);
    } else {
        log::info("Renderer: {}; the GPU renderer cannot run here: {}", platform->m_active->name(), platform->m_gpuWhy);
    }
    // Where creators' shaders run (docs/shaders.md#where-shaders-run); the phone checks read this line.
    log::info("Shaders: {}", platform->m_active->bakesOnGpu()
                                 ? "worked out on the graphics chip"
                                 : "worked out on the processor (the classic renderer draws their pictures)");
    // And screen effects (docs/screen-effects.md#where-effects-run); the phone checks read this too.
    if (platform->m_active->effectsOnGpu()) {
        log::info("Screen effects: worked out on the graphics chip");
    } else {
        log::info("Screen effects: worked out on the processor, on at most {} pixels", render::processorEffectPixels());
    }
    return platform;
}

void SdlPlatform::startGpu(bool asked) {
    m_gpuDevice = GpuRenderer2D::createDevice(m_gpuWhy);
    if (m_gpuDevice == nullptr) return;
    // SDL's renderer on the same GPU device shows the frames, takes input
    // coordinates and draws the launcher, as with the classic renderer.
    m_renderer = SDL_CreateGPURenderer(m_gpuDevice, m_window);
    bool present = m_renderer != nullptr;
    if (!present) {
        m_gpuWhy = std::format("the window cannot show it ({})", SDL_GetError());
        // A test without a real window (SDL's dummy or offscreen video) that
        // asked for the GPU renderer still draws with it, off the screen.
        const char* video = SDL_GetCurrentVideoDriver();
        const bool noRealWindow =
            video != nullptr && (std::string_view(video) == "dummy" || std::string_view(video) == "offscreen");
        if (asked && noRealWindow) m_renderer = SDL_CreateRenderer(m_window, nullptr);
    }
    if (m_renderer != nullptr) {
        std::string why;
        m_gpu = GpuRenderer2D::create(m_gpuDevice, m_renderer, present, why);
        if (m_gpu) {
            if (present) m_gpuWhy.clear();
            return;
        }
        m_gpuWhy = why;
        SDL_DestroyRenderer(m_renderer);
        m_renderer = nullptr;
    }
    SDL_DestroyGPUDevice(m_gpuDevice);
    m_gpuDevice = nullptr;
}

void SdlPlatform::frameShown() {
    if (m_gpuStartFile.empty() || ++m_framesShown < kFramesToTrustGpu) return;
    removeGpuStartFile(m_gpuStartFile);
    m_gpuStartFile.clear();
    log::debug("The GPU renderer started well ({} frames shown)", m_framesShown);
}

SdlPlatform::~SdlPlatform() {
    removeGpuStartFile(m_gpuStartFile); // closed normally: the GPU renderer did not stop the app
    if (m_haptic != nullptr) SDL_CloseHaptic(m_haptic);
    if (m_hapticTried && SDL_WasInit(SDL_INIT_HAPTIC) != 0) SDL_QuitSubSystem(SDL_INIT_HAPTIC);
    for (SDL_Gamepad* pad : m_pads) SDL_CloseGamepad(pad);
    if (SDL_WasInit(SDL_INIT_GAMEPAD) != 0) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    m_gpu.reset();        // textures must be destroyed before the renderer
    m_renderer2d.reset();
    if (m_renderer != nullptr) SDL_DestroyRenderer(m_renderer);
    if (m_gpuDevice != nullptr) SDL_DestroyGPUDevice(m_gpuDevice); // after SDL's renderer, which uses it
    if (m_window != nullptr) SDL_DestroyWindow(m_window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

bool SdlPlatform::processEvent(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_QUIT:
            return true;
        case SDL_EVENT_TEXT_INPUT:
            if (m_typing && event.text.text != nullptr && m_typed.text.size() < 1024) m_typed.text += event.text.text;
            m_composing.clear();
            break;
        case SDL_EVENT_TEXT_EDITING:
            if (m_typing) {
                m_composing = event.edit.text != nullptr ? event.edit.text : "";
                if (m_composing.size() > 256) m_composing.clear();
            }
            break;
        case SDL_EVENT_SCREEN_KEYBOARD_SHOWN:
            m_screenKeyboard = true;
            break;
        case SDL_EVENT_SCREEN_KEYBOARD_HIDDEN:
            if (m_typing && m_screenKeyboard) m_typed.keyboardClosed = true;
            m_screenKeyboard = false;
            break;
        case SDL_EVENT_KEY_DOWN: {
            const Key key = keyFromScancode(event.key.scancode);
            if (m_typing) {
                if (key == Key::Backspace) {
                    // A backspace removes typed text not yet taken first.
                    if (!m_typed.text.empty()) {
                        std::size_t cut = m_typed.text.size() - 1;
                        while (cut > 0 && (static_cast<unsigned char>(m_typed.text[cut]) & 0xC0) == 0x80) --cut;
                        m_typed.text.resize(cut);
                    } else {
                        ++m_typed.backspaces;
                    }
                }
                if (key == Key::Enter) m_typed.enter = true;
                if (key == Key::Escape) m_typed.escape = true;
            }
            if (key != Key::Unknown) {
                const auto index = static_cast<std::size_t>(key);
                if (!event.key.repeat) m_pressed[index] = true;
                m_down[index] = true;
            }
            break;
        }
        case SDL_EVENT_KEY_UP: {
            const Key key = keyFromScancode(event.key.scancode);
            if (key != Key::Unknown) m_down[static_cast<std::size_t>(key)] = false;
            break;
        }
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            // Turned, resized, moved to another screen: the game fits again.
            if (m_presenting) applyPresentation();
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            // Key-up events are not delivered while unfocused; avoid stuck keys.
            m_down = {};
            m_fingers.clear();
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (SDL_Gamepad* pad = SDL_OpenGamepad(event.gdevice.which)) {
                m_pads.push_back(pad);
                const char* name = SDL_GetGamepadName(pad);
                log::info("Gamepad connected: {}", name ? name : "?");
                if (m_padChanges.size() < 8) m_padChanges.push_back({name ? name : "", true});
                m_lastPadUse = secondsSinceStart();
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            for (auto it = m_pads.begin(); it != m_pads.end(); ++it) {
                if (SDL_GetGamepadID(*it) == event.gdevice.which) {
                    const char* name = SDL_GetGamepadName(*it);
                    log::info("Gamepad removed: {}", name ? name : "?");
                    if (m_padChanges.size() < 8) m_padChanges.push_back({name ? name : "", false});
                    SDL_CloseGamepad(*it);
                    m_pads.erase(it);
                    break;
                }
            }
            updatePad();
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            updatePad();
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (event.button.button == SDL_BUTTON_LEFT && event.button.which != SDL_TOUCH_MOUSEID) {
                SDL_Event e = event;
                SDL_ConvertEventToRenderCoordinates(m_renderer, &e);
                if (m_clicks.size() < 16) m_clicks.push_back({e.button.x, e.button.y});
                m_mouse = Vec2{e.button.x, e.button.y};
                m_mouseDown = true;
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button == SDL_BUTTON_LEFT && event.button.which != SDL_TOUCH_MOUSEID) m_mouseDown = false;
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (event.motion.which != SDL_TOUCH_MOUSEID) {
                SDL_Event e = event;
                SDL_ConvertEventToRenderCoordinates(m_renderer, &e);
                m_mouse = Vec2{e.motion.x, e.motion.y};
            }
            break;
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED: {
            // Into the game's virtual pixels (SDL undoes the window scaling).
            SDL_Event e = event;
            SDL_ConvertEventToRenderCoordinates(m_renderer, &e);
            const Vec2 p{e.tfinger.x, e.tfinger.y};
            if (event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED) {
                m_fingers.erase(event.tfinger.fingerID);
            } else {
                m_fingers[event.tfinger.fingerID] = p;
                if (event.type == SDL_EVENT_FINGER_DOWN) {
                    if (m_taps.size() < 32) m_taps.push_back(p);
                    m_touchUsed = true;
                    m_lastTouchUse = secondsSinceStart();
                }
            }
            break;
        }
        default:
            break;
    }
    return false;
}

void SdlPlatform::updatePad() {
    PadStates now{};
    const auto press = [&now](PadButton b) { now[static_cast<std::size_t>(b)] = true; };
    for (SDL_Gamepad* pad : m_pads) {
        const std::pair<SDL_GamepadButton, PadButton> buttons[] = {
            {SDL_GAMEPAD_BUTTON_SOUTH, PadButton::South},
            {SDL_GAMEPAD_BUTTON_EAST, PadButton::East},
            {SDL_GAMEPAD_BUTTON_WEST, PadButton::West},
            {SDL_GAMEPAD_BUTTON_NORTH, PadButton::North},
            {SDL_GAMEPAD_BUTTON_BACK, PadButton::Back},
            {SDL_GAMEPAD_BUTTON_START, PadButton::Start},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PadButton::LeftShoulder},
            {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PadButton::RightShoulder},
            {SDL_GAMEPAD_BUTTON_DPAD_UP, PadButton::DPadUp},
            {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PadButton::DPadDown},
            {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PadButton::DPadLeft},
            {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PadButton::DPadRight},
        };
        for (const auto& [sdl, ours] : buttons) {
            if (SDL_GetGamepadButton(pad, sdl)) press(ours);
        }
        // The left stick counts as the D-pad past 43 % of its travel, in
        // eight 45-degree sectors: running right with the stick a little
        // high does not also press up (which jumps in many games).
        constexpr float kThreshold = 14000.0f;
        constexpr float kTan22 = 0.4142f;
        const float x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
        const float y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (x * x + y * y > kThreshold * kThreshold) {
            if (std::fabs(x) > kTan22 * std::fabs(y)) press(x < 0 ? PadButton::DPadLeft : PadButton::DPadRight);
            if (std::fabs(y) > kTan22 * std::fabs(x)) press(y < 0 ? PadButton::DPadUp : PadButton::DPadDown);
        }
    }
    for (std::size_t i = 0; i < kPadButtonCount; ++i) {
        if (now[i] && !m_padDown[i]) m_padPressed[i] = true;
    }
    if (now != PadStates{}) m_lastPadUse = secondsSinceStart();
    m_padDown = now;
}

std::optional<Vec2> SdlPlatform::padStick() const {
    // A round dead zone (worn sticks rest a little off centre), and the rest of
    // the travel stretched to 0..1 so a gentle push walks slowly; full speed
    // a little before the edge, which not every stick reaches.
    constexpr float kDead = 0.18f;
    constexpr float kFull = 0.92f;
    std::optional<Vec2> best;
    float bestLength = 0.0f;
    for (SDL_Gamepad* pad : m_pads) {
        const float x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
        const float y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
        const float length = std::sqrt(x * x + y * y);
        if (length <= kDead || length <= bestLength) continue;
        const float scaled = std::min(1.0f, (length - kDead) / (kFull - kDead));
        best = Vec2{x / length * scaled, y / length * scaled};
        bestLength = length;
    }
    return best;
}

void SdlPlatform::openHaptic() {
    if (m_hapticTried) return;
    m_hapticTried = true;
#if defined(__ANDROID__)
    // SDL offers the phone's vibrator as a haptic device ("VIBRATOR_SERVICE";
    // needs the VIBRATE permission, which the app asks for in its manifest).
    if (!SDL_InitSubSystem(SDL_INIT_HAPTIC)) {
        log::debug("No vibration: {}", SDL_GetError());
        return;
    }
    int count = 0;
    SDL_HapticID* ids = SDL_GetHaptics(&count);
    for (int i = 0; ids != nullptr && i < count && m_haptic == nullptr; ++i) {
        const char* name = SDL_GetHapticNameForID(ids[i]);
        if (name == nullptr || std::string_view(name) != "VIBRATOR_SERVICE") continue;
        m_haptic = SDL_OpenHaptic(ids[i]);
        if (m_haptic != nullptr && !SDL_InitHapticRumble(m_haptic)) {
            SDL_CloseHaptic(m_haptic);
            m_haptic = nullptr;
        }
    }
    SDL_free(ids);
    log::info("Vibration: {}", m_haptic != nullptr ? "the phone's motor" : "none");
#endif
}

bool SdlPlatform::canVibrate() const {
    for (SDL_Gamepad* pad : m_pads) {
        if (SDL_GetBooleanProperty(SDL_GetGamepadProperties(pad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false)) return true;
    }
#if defined(__APPLE__) && TARGET_OS_IOS
    return px_ios_can_vibrate();
#else
    const_cast<SdlPlatform*>(this)->openHaptic();
    return m_haptic != nullptr;
#endif
}

bool SdlPlatform::vibrate(float strength, float seconds) {
    if (!(strength > 0.0f) || !(seconds > 0.0f)) return false;
    strength = std::min(strength, 1.0f);
    seconds = std::min(seconds, 2.0f);
    const auto ms = static_cast<Uint32>(std::lround(seconds * 1000.0f));
    bool any = false;
    for (SDL_Gamepad* pad : m_pads) {
        const auto level = static_cast<Uint16>(std::lround(strength * 65535.0f));
        // Both motors: the heavy one a little softer, so a light buzz stays light.
        any = SDL_RumbleGamepad(pad, static_cast<Uint16>(level * 3 / 4), level, ms) || any;
    }
#if defined(__APPLE__) && TARGET_OS_IOS
    any = px_ios_vibrate(strength, seconds) || any;
#else
    openHaptic();
    if (m_haptic != nullptr) any = SDL_PlayHapticRumble(m_haptic, strength, ms) || any;
#endif
    return any;
}

void SdlPlatform::tapFeedback() {
    // Phones only: a gamepad rumbling at every touch of the screen would be odd.
#if defined(__APPLE__) && TARGET_OS_IOS
    px_ios_vibrate(0.25f, 0.012f);
#else
    openHaptic();
    if (m_haptic != nullptr) SDL_PlayHapticRumble(m_haptic, 0.35f, 15);
#endif
}

Vec2 SdlPlatform::screenPoint(Vec2 p) const {
    float x = 0.0f;
    float y = 0.0f;
    SDL_RenderCoordinatesToWindow(m_renderer, p.x, p.y, &x, &y);
    const float density = SDL_GetWindowPixelDensity(m_window);
    return {x * density, y * density};
}

float SdlPlatform::outputPixelsPerMm() const {
    // SDL reports a display scale relative to each system's base density:
    // 160 dots per inch on Android, about 163 per point on iPhones, 96 on
    // Windows and Linux, about 110 for macOS points.
    const float scale = SDL_GetWindowDisplayScale(m_window);
    if (!(scale > 0.0f)) return 0.0f;
    const std::string_view platform = SDL_GetPlatform();
    const float baseDpi = m_pointsPerInch > 0.0f    ? m_pointsPerInch
                          : platform == "Android" ? 160.0f
                          : platform == "iOS"     ? 163.0f
                          : platform == "macOS"   ? 110.0f
                                                  : 96.0f;
    return scale * baseDpi / 25.4f;
}

float SdlPlatform::virtualPixelsPerMm() const {
    // Output pixels per virtual pixel: the scale the game is drawn at.
    if (!(m_gameScale > 0.0f)) return 0.0f;
    return outputPixelsPerMm() / m_gameScale;
}

float SdlPlatform::displayScale() const {
    const float scale = SDL_GetWindowDisplayScale(m_window);
    return scale > 0.0f ? scale : 1.0f;
}

double SdlPlatform::refreshRate() const {
    const SDL_DisplayID display = SDL_GetDisplayForWindow(m_window);
    const SDL_DisplayMode* mode = display != 0 ? SDL_GetCurrentDisplayMode(display) : nullptr;
    return mode != nullptr && mode->refresh_rate > 0.0f ? static_cast<double>(mode->refresh_rate) : 0.0;
}

bool SdlPlatform::onBattery(int& percent) {
    int seconds = -1;
    percent = -1;
    const SDL_PowerState state = SDL_GetPowerInfo(&seconds, &percent);
    return state == SDL_POWERSTATE_ON_BATTERY;
}

Rect SdlPlatform::safeWindowArea() const {
    int winW = 0;
    int winH = 0;
    SDL_GetWindowSize(m_window, &winW, &winH);
    const Rect whole{0.0f, 0.0f, static_cast<float>(winW), static_cast<float>(winH)};
    if (m_safeOverride) {
        return {m_safeOverride->left, m_safeOverride->top, whole.w - m_safeOverride->left - m_safeOverride->right,
                whole.h - m_safeOverride->top - m_safeOverride->bottom};
    }
    if (SDL_Rect area{}; SDL_GetWindowSafeArea(m_window, &area) && area.w > 0 && area.h > 0) {
        return {static_cast<float>(area.x), static_cast<float>(area.y), static_cast<float>(area.w),
                static_cast<float>(area.h)};
    }
    return whole;
}

bool SdlPlatform::handheld() const {
    static const bool mobile =
        std::string_view(SDL_GetPlatform()) == "Android" || std::string_view(SDL_GetPlatform()) == "iOS";
    return mobile || m_handheld;
}

std::vector<SdlPlatform::Finger> SdlPlatform::fingers() const {
    std::vector<Finger> out;
    out.reserve(m_fingers.size());
    for (const auto& [id, p] : m_fingers) out.push_back({id, p});
    return out;
}

std::vector<Vec2> SdlPlatform::touches() const {
    std::vector<Vec2> out;
    out.reserve(m_fingers.size());
    for (const auto& [id, p] : m_fingers) out.push_back(p);
    return out;
}

void SdlPlatform::setVsync(bool on) {
    if (!SDL_SetRenderVSync(m_renderer, on ? 1 : 0)) log::debug("VSync: {}", SDL_GetError());
}

void SdlPlatform::setPresentation(Presentation presentation) {
    m_presentation = presentation;
    if (m_presenting) applyPresentation();
}

void SdlPlatform::applyPresentation() {
    // The window's pixels, and its safe area (away from notches, rounded
    // corners and the home bar) in those pixels.
    int outW = 0;
    int outH = 0;
    SDL_GetRenderOutputSize(m_renderer, &outW, &outH);
    int winW = 0;
    int winH = 0;
    SDL_GetWindowSize(m_window, &winW, &winH);
    const float density = winW > 0 ? static_cast<float>(outW) / static_cast<float>(winW) : 1.0f;
    Rect safe{0.0f, 0.0f, static_cast<float>(outW), static_cast<float>(outH)};
    if (m_safeOverride) {
        safe = {m_safeOverride->left * density, m_safeOverride->top * density,
                static_cast<float>(outW) - (m_safeOverride->left + m_safeOverride->right) * density,
                static_cast<float>(outH) - (m_safeOverride->top + m_safeOverride->bottom) * density};
    } else if (SDL_Rect area{}; SDL_GetWindowSafeArea(m_window, &area) && area.w > 0 && area.h > 0) {
        safe = {static_cast<float>(area.x) * density, static_cast<float>(area.y) * density,
                static_cast<float>(area.w) * density, static_cast<float>(area.h) * density};
    }
    render::PresentationInput in;
    in.base = m_base;
    in.safe = safe;
    in.integer = m_presentation == Presentation::IntegerScale;
    in.expand = m_expand;
    const render::PresentationLayout layout = render::computePresentation(in);
    // Drawing in game pixels: scaled, from the corner of the game's area,
    // clipped to it. SDL turns touches and the mouse back the same way.
    SDL_SetRenderTarget(m_renderer, nullptr);
    SDL_SetRenderLogicalPresentation(m_renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_SetRenderScale(m_renderer, layout.scale, layout.scale);
    const int vx = static_cast<int>(std::lround(layout.area.x / layout.scale));
    const int vy = static_cast<int>(std::lround(layout.area.y / layout.scale));
    const SDL_Rect viewport{vx, vy, layout.size.x, layout.size.y};
    SDL_SetRenderViewport(m_renderer, &viewport);
    m_gameScale = layout.scale;
    m_gameArea = {static_cast<float>(vx) * layout.scale, static_cast<float>(vy) * layout.scale, layout.area.w,
                  layout.area.h};
    const bool changed = layout.size != m_virtual || outW != m_lastOutput.x || outH != m_lastOutput.y ||
                         safe.x != m_lastSafe.x || safe.y != m_lastSafe.y || safe.w != m_lastSafe.w ||
                         safe.h != m_lastSafe.h;
    m_virtual = layout.size;
    m_lastOutput = {outW, outH};
    m_lastSafe = safe;
    if (changed) {
        ++m_screenChanges;
        log::info("Screen {}x{} (safe area {:.0f},{:.0f} {:.0f}x{:.0f}), the game {}x{} at {:.2f}x", outW, outH, safe.x,
                  safe.y, safe.w, safe.h, m_virtual.x, m_virtual.y, m_gameScale);
    }
}

void SdlPlatform::reconfigure(const WindowSettings& settings) {
    SDL_SetWindowTitle(m_window, settings.title.c_str());
    SDL_SetRenderTarget(m_renderer, nullptr);
    SDL_SetRenderScale(m_renderer, 1.0f, 1.0f); // the launcher scales for high-density screens
    m_base = settings.virtualResolution;
    m_virtual = settings.virtualResolution;
    m_presentation = settings.presentation;
    m_expand = settings.expand;
    m_safeOverride = settings.safeArea;
    m_pointsPerInch = settings.pointsPerInch;
    m_handheld = settings.handheld;
    m_presenting = true;
    applyPresentation();
    setVsync(settings.vsync);
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, settings.mouseAsTouch ? "1" : "0");
    clearInput();
}

void SdlPlatform::useWindowPixels() {
    m_presenting = false;
    SDL_SetRenderLogicalPresentation(m_renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_SetRenderTarget(m_renderer, nullptr);
    SDL_SetRenderViewport(m_renderer, nullptr);
    SDL_SetRenderScale(m_renderer, 1.0f, 1.0f);
    // The launcher then asks for its own way (setOrientation): two requests
    // at once can make iOS drop the next one (a game's).
}

void SdlPlatform::setOrientation(Orientation orientation) {
    if (hasScreenKeyboard()) {
        log::info("Held {}", orientation == Orientation::Landscape  ? "sideways"
                             : orientation == Orientation::Portrait ? "upright"
                                                                    : "either way");
    }
#if defined(__ANDROID__)
    // Activity.setRequestedOrientation: the user's rotation lock is kept
    // within the ways allowed (USER_LANDSCAPE 11, USER_PORTRAIT 12, FULL_USER 13).
    const int value = orientation == Orientation::Landscape ? 11 : orientation == Orientation::Portrait ? 12 : 13;
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (env != nullptr && activity != nullptr) {
        jclass type = env->GetObjectClass(activity);
        jmethodID set = env->GetMethodID(type, "setRequestedOrientation", "(I)V");
        if (set != nullptr) env->CallVoidMethod(activity, set, value);
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(type);
        env->DeleteLocalRef(activity);
    }
#elif defined(__APPLE__) && TARGET_OS_IOS
    SDL_SetHint(SDL_HINT_ORIENTATIONS, orientation == Orientation::Landscape ? "LandscapeLeft LandscapeRight"
                                       : orientation == Orientation::Portrait
                                           ? "Portrait"
                                           : "LandscapeLeft LandscapeRight Portrait");
    px_ios_update_orientation(
        SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr),
        orientation == Orientation::Landscape ? 0 : orientation == Orientation::Portrait ? 1 : 2);
#else
    (void)orientation; // a window on a computer is shaped by the game itself
#endif
}

void SdlPlatform::clearInput() {
    m_down = {};
    m_pressed = {};
    m_padPressed = {};
    m_fingers.clear();
    m_taps.clear();
}

namespace {

Status savePng(SDL_Surface* surface, const std::filesystem::path& path) {
    if (surface == nullptr) {
        return makeError(ErrorCode::Unsupported, "Could not read back the frame: {}", SDL_GetError());
    }
    const bool saved = SDL_SavePNG(surface, path.string().c_str());
    SDL_DestroySurface(surface);
    if (!saved) {
        return makeError(ErrorCode::IoError, "Could not save {}: {}", path.string(), SDL_GetError());
    }
    return {};
}

} // namespace

Status SdlPlatform::saveWindowScreenshot(const std::filesystem::path& path) {
    return savePng(SDL_RenderReadPixels(m_renderer, nullptr), path);
}

Status SdlPlatform::saveScreenshot(const std::filesystem::path& path) {
    return savePng(m_active->readPixels(), path);
}

double SdlPlatform::secondsSinceStart() const { return static_cast<double>(SDL_GetTicksNS()) * 1.0e-9; }

std::string SdlPlatform::description() const {
    const char* driver = SDL_GetCurrentVideoDriver();
    const std::string renderer = m_active != nullptr ? m_active->name() : std::string("?");
    return std::format("video driver '{}', renderer '{}'", driver ? driver : "?", renderer);
}

void SdlPlatform::startTyping() {
    if (m_typing) return;
    m_typing = true;
    m_typed = {};
    m_composing.clear();
    // A chat line: sentences start with a capital, the keyboard may correct
    // words, and Enter sends rather than starting a new line.
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_TEXT);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_SENTENCES);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, false);
    SDL_StartTextInputWithProperties(m_window, props);
    SDL_DestroyProperties(props);
}

void SdlPlatform::stopTyping() {
    if (!m_typing) return;
    m_typing = false;
    m_typed = {};
    m_composing.clear();
    SDL_StopTextInput(m_window);
}

void SdlPlatform::setTypingArea(const Rect& box, float cursorX) {
    if (!m_typing || m_renderer == nullptr) return;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0, cx = 0, cy = 0;
    SDL_RenderCoordinatesToWindow(m_renderer, box.x, box.y, &x0, &y0);
    SDL_RenderCoordinatesToWindow(m_renderer, box.x + box.w, box.y + box.h, &x1, &y1);
    SDL_RenderCoordinatesToWindow(m_renderer, cursorX, box.y, &cx, &cy);
    const SDL_Rect rect{static_cast<int>(x0), static_cast<int>(y0), std::max(1, static_cast<int>(x1 - x0)),
                        std::max(1, static_cast<int>(y1 - y0))};
    SDL_SetTextInputArea(m_window, &rect, std::max(0, static_cast<int>(cx - x0)));
}

bool SdlPlatform::hasScreenKeyboard() { return SDL_HasScreenKeyboardSupport(); }

SdlPlatform::TypedInput SdlPlatform::takeTyped() { return std::exchange(m_typed, {}); }

} // namespace px::platform
