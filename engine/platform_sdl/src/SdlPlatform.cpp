#include "px/platform_sdl/SdlPlatform.hpp"

#include "px/platform_sdl/SdlKeys.hpp"

#include "px/core/Log.hpp"
#include "px/core/Version.hpp"

#include <SDL3/SDL.h>

#include <format>

namespace px::platform {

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
    const int width = settings.virtualResolution.x * settings.windowScale;
    const int height = settings.virtualResolution.y * settings.windowScale;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    // Phones and tablets: full screen, held the way the game is shaped (a
    // fixed window makes SDL keep the orientation the app declares).
    const SDL_WindowFlags flags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#else
    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#endif
    if (!SDL_CreateWindowAndRenderer(settings.title.c_str(), width, height, flags, &platform->m_window,
                                     &platform->m_renderer)) {
        return makeError(ErrorCode::Unsupported, "Could not create a window and renderer: {}", SDL_GetError());
    }
    if (settings.position) SDL_SetWindowPosition(platform->m_window, settings.position->x, settings.position->y);
    // The game draws at the virtual resolution; SDL scales it to the window.
    const SDL_RendererLogicalPresentation mode = settings.presentation == Presentation::IntegerScale
                                                     ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
                                                     : SDL_LOGICAL_PRESENTATION_LETTERBOX;
    if (!SDL_SetRenderLogicalPresentation(platform->m_renderer, settings.virtualResolution.x,
                                          settings.virtualResolution.y, mode)) {
        log::warn("SDL_SetRenderLogicalPresentation failed: {}", SDL_GetError());
    }
    if (!SDL_SetRenderVSync(platform->m_renderer, settings.vsync ? 1 : 0)) {
        log::debug("VSync setting not supported by this renderer: {}", SDL_GetError());
    }
    platform->m_renderer2d = std::make_unique<SdlRenderer2D>(platform->m_renderer);
    platform->m_virtual = settings.virtualResolution;
    log::info("Window {}x{} ({})", width, height, platform->description());
    return platform;
}

SdlPlatform::~SdlPlatform() {
    for (SDL_Gamepad* pad : m_pads) SDL_CloseGamepad(pad);
    if (SDL_WasInit(SDL_INIT_GAMEPAD) != 0) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    m_renderer2d.reset(); // textures must be destroyed before the renderer
    if (m_renderer != nullptr) SDL_DestroyRenderer(m_renderer);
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
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            // Key-up events are not delivered while unfocused; avoid stuck keys.
            m_down = {};
            m_fingers.clear();
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (SDL_Gamepad* pad = SDL_OpenGamepad(event.gdevice.which)) {
                m_pads.push_back(pad);
                log::info("Gamepad connected: {}", SDL_GetGamepadName(pad) ? SDL_GetGamepadName(pad) : "?");
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            for (auto it = m_pads.begin(); it != m_pads.end(); ++it) {
                if (SDL_GetGamepadID(*it) == event.gdevice.which) {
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
                    m_taps.push_back(p);
                    m_touchUsed = true;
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
    m_padDown = now;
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
    const SDL_RendererLogicalPresentation mode = presentation == Presentation::IntegerScale
                                                     ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
                                                     : SDL_LOGICAL_PRESENTATION_LETTERBOX;
    SDL_SetRenderLogicalPresentation(m_renderer, m_virtual.x, m_virtual.y, mode);
}

void SdlPlatform::reconfigure(const WindowSettings& settings) {
    SDL_SetWindowTitle(m_window, settings.title.c_str());
    SDL_SetRenderTarget(m_renderer, nullptr);
    SDL_SetRenderScale(m_renderer, 1.0f, 1.0f); // the launcher scales for high-density screens
    m_virtual = settings.virtualResolution;
    setPresentation(settings.presentation);
    setVsync(settings.vsync);
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, settings.mouseAsTouch ? "1" : "0");
    clearInput();
}

void SdlPlatform::useWindowPixels() {
    SDL_SetRenderLogicalPresentation(m_renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_SetRenderTarget(m_renderer, nullptr);
}

void SdlPlatform::clearInput() {
    m_down = {};
    m_pressed = {};
    m_padPressed = {};
    m_fingers.clear();
    m_taps.clear();
}

Status SdlPlatform::saveScreenshot(const std::filesystem::path& path) {
    SDL_Surface* surface = SDL_RenderReadPixels(m_renderer, nullptr);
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

double SdlPlatform::secondsSinceStart() const { return static_cast<double>(SDL_GetTicksNS()) * 1.0e-9; }

std::string SdlPlatform::description() const {
    const char* driver = SDL_GetCurrentVideoDriver();
    const char* renderer = m_renderer ? SDL_GetRendererName(m_renderer) : nullptr;
    return std::format("video driver '{}', renderer '{}'", driver ? driver : "?", renderer ? renderer : "?");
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
