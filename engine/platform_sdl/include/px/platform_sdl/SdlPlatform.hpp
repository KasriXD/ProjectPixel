#pragma once

#include "px/core/Keys.hpp"
#include "px/core/Math.hpp"
#include "px/core/Result.hpp"
#include "px/platform_sdl/GpuRenderer2D.hpp"
#include "px/platform_sdl/SdlRenderer2D.hpp"

#include <filesystem>
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

union SDL_Event;
struct SDL_Window;
struct SDL_Renderer;
struct SDL_Gamepad;
struct SDL_Haptic;
struct SDL_GPUDevice;

namespace px::platform {

enum class Presentation {
    IntegerScale, // whole-number scaling with borders: crisp pixel art
    Letterbox,    // fractional scaling preserving aspect ratio
};

// Which renderer draws the game (docs/gpu-renderer.md). Automatic: the GPU
// renderer where it can run (computers, Android 10 and later, iPhones), else
// the classic one (browsers, older phones, and a device where the GPU
// renderer once stopped the app as it started).
enum class RendererChoice { Automatic, Gpu, Classic };
[[nodiscard]] const char* rendererChoiceName(RendererChoice choice); // "auto", "gpu", "classic"
[[nodiscard]] std::optional<RendererChoice> rendererChoiceFromName(std::string_view name);

// Why "Automatic" keeps the classic renderer here without trying the GPU one
// (empty: it tries). `browser`: running in a web page; `androidApiLevel`:
// Android's API level (0 elsewhere). Older Android phones' Vulkan drivers
// are often unreliable: Android 10 (API level 29) is the first that needs
// Vulkan 1.1 on every new 64-bit phone.
[[nodiscard]] std::string automaticKeepsClassic(bool browser, int androidApiLevel);
constexpr int kFirstAndroidForGpu = 29;

// The GPU renderer's start file (WindowSettings::gpuStartFile) says that it
// stopped this version of the app while starting: then it is not tried again
// until an update, or until the player changes the renderer setting.
[[nodiscard]] bool gpuStoppedTheApp(const std::filesystem::path& file, std::string_view version);

// How a phone or tablet is held while the game runs.
enum class Orientation { Landscape, Portrait, Any };

// Insets from the window's edges (window points) that the game keeps clear
// of: a notch, rounded corners, a home bar. Normally from the system; set
// to try a phone's shape on a computer (px-player --safe-area).
struct SafeInsets {
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
};

struct WindowSettings {
    std::string title;
    Vec2i virtualResolution{320, 180};
    Presentation presentation = Presentation::IntegerScale;
    bool expand = false; // screens shaped unlike the game show more of it (docs/input-devices.md#screen-shapes)
    std::optional<Vec2i> windowSize; // the window's size in points (default: the resolution times windowScale)
    std::optional<SafeInsets> safeArea;
    int windowScale = 3;
    bool vsync = true;
    std::optional<Vec2i> position; // screen position of the window's top-left corner (default: centred)
    bool mouseAsTouch = false;     // the mouse acts as a finger (trying touch controls on a desktop)
    // Trying a phone or tablet on a computer (px-player --device): how many
    // window points make an inch there (0: this screen's own), and that the
    // screen counts as a phone's or tablet's.
    float pointsPerInch = 0.0f;
    bool handheld = false;
    RendererChoice renderer = RendererChoice::Automatic;
    // SDL's classic renderer by this name ("vulkan", "opengles2", "metal"...;
    // empty: SDL's own choice). The picture checks on phones use it to draw
    // with the classic renderer on the GPU renderer's interface.
    std::string renderDriver;
    // A file kept while the GPU renderer starts (the player's settings
    // folder; empty: none). Written before it starts and removed once 30
    // frames were shown or the app closes: still there at the next start, it
    // means the GPU renderer stopped the app, and the classic one is used.
    std::filesystem::path gpuStartFile;
};

// Owns the SDL window and renderer and tracks keyboard state.
// The application owns the main loop (SDL main callbacks) and forwards every
// SDL event to processEvent().
class SdlPlatform {
public:
    [[nodiscard]] static Result<std::unique_ptr<SdlPlatform>> create(const WindowSettings& settings);
    ~SdlPlatform();
    SdlPlatform(const SdlPlatform&) = delete;
    SdlPlatform& operator=(const SdlPlatform&) = delete;

    // Returns true when the event requests that the application quit.
    bool processEvent(const SDL_Event& event);

    [[nodiscard]] const KeyStates& keysDown() const { return m_down; }
    // Keys pressed since the last clearPressedKeys(); catches taps shorter than a tick.
    [[nodiscard]] const KeyStates& keysPressed() const { return m_pressed; }
    void clearPressedKeys() { m_pressed = {}; }

    // Gamepads: every connected pad counts (one local player).
    [[nodiscard]] const PadStates& padDown() const { return m_padDown; }
    [[nodiscard]] const PadStates& padPressed() const { return m_padPressed; }
    void clearPressedPad() { m_padPressed = {}; }
    [[nodiscard]] int gamepadCount() const { return static_cast<int>(m_pads.size()); }
    // A gamepad's left stick past its dead zone, as a vector at most 1 long
    // (right and down positive); nothing while every stick rests.
    [[nodiscard]] std::optional<Vec2> padStick() const;
    // When a gamepad was last used (a button, or a stick pushed past halfway), and
    // when the screen was last touched: secondsSinceStart(), or -1 for never.
    [[nodiscard]] double lastPadUse() const { return m_lastPadUse; }
    [[nodiscard]] double lastTouchUse() const { return m_lastTouchUse; }
    // Gamepads connected or removed since the last call (for a notice).
    struct PadChange {
        std::string name;
        bool connected = true;
    };
    [[nodiscard]] std::vector<PadChange> takePadChanges() { return std::exchange(m_padChanges, {}); }

    // Vibration (docs/input-devices.md#vibration): the phone's own motor (Android,
    // iPhone) and every gamepad that rumbles. strength 0..1, at most 2 seconds.
    // False when nothing here can vibrate.
    bool vibrate(float strength, float seconds);
    [[nodiscard]] bool canVibrate() const;
    // A short, light tap (pressing an on-screen button).
    void tapFeedback();

    // How many of the game's virtual pixels make a millimetre on this screen
    // (an estimate from the display's scale: sizes touch controls); 0 if unknown.
    [[nodiscard]] float virtualPixelsPerMm() const;
    // The same in the screen's own pixels; 0 if unknown.
    [[nodiscard]] float outputPixelsPerMm() const;
    // Screen pixels per point: the system's own scale for text (1 on a plain
    // computer screen, 2 or 3 on phones).
    [[nodiscard]] float displayScale() const;
    // The screen's refresh rate in frames a second (0: unknown), for frame pacing
    // (docs/performance.md#smooth-frames).
    [[nodiscard]] double refreshRate() const;
    // The battery: true with `percent` (0-100, or -1 when unknown) when the
    // device runs on its battery, not plugged in (docs/performance.md#battery-saver).
    [[nodiscard]] static bool onBattery(int& percent);
    // A phone or a tablet (or trying one: WindowSettings::handheld).
    [[nodiscard]] bool handheld() const;
    // The window's safe area (away from a notch, rounded corners and the home
    // bar) in window units: the system's, or WindowSettings::safeArea.
    [[nodiscard]] Rect safeWindowArea() const;
    // The window in the screen's own pixels.
    [[nodiscard]] Vec2i outputSize() const { return m_lastOutput; }
    // Where a point of the game (virtual pixels) is in the window, in the
    // screen's own pixels (for tests that touch the screen from outside).
    [[nodiscard]] Vec2 screenPoint(Vec2 virtualPoint) const;

    // Fingers on a touch screen, in virtual-resolution pixels.
    [[nodiscard]] std::vector<Vec2> touches() const;
    // The same with each finger's id, which stays the same while it is down.
    struct Finger {
        std::uint64_t id = 0;
        Vec2 position;
    };
    [[nodiscard]] std::vector<Finger> fingers() const;
    // Points touched since the last clearTaps(): quick taps between frames count.
    [[nodiscard]] const std::vector<Vec2>& taps() const { return m_taps; }
    void clearTaps() { m_taps.clear(); }
    // Left mouse clicks since the last clearClicks(), in the game's virtual pixels (not
    // the clicks SDL makes from touches: those are taps).
    [[nodiscard]] const std::vector<Vec2>& clicks() const { return m_clicks; }
    void clearClicks() { m_clicks.clear(); }

    // Typing (the chat box, docs/chat.md): while on, the system's text input
    // (with its keyboard on phones) delivers typed text, and Enter, Escape and
    // Backspace (repeats included) are kept in order with it.
    void startTyping();
    void stopTyping();
    [[nodiscard]] bool typing() const { return m_typing; }
    struct TypedInput {
        std::string text; // UTF-8 typed since the last call
        int backspaces = 0;
        bool enter = false;
        bool escape = false;
        bool keyboardClosed = false; // the player put the on-screen keyboard away
    };
    [[nodiscard]] TypedInput takeTyped();
    // The word being put together (a phone keyboard's suggestion, an input
    // method's composition) before it is typed; shown after the text.
    [[nodiscard]] const std::string& composing() const { return m_composing; }
    // Where the text box is (virtual pixels), so the system keeps it in view
    // above its keyboard and puts its suggestions next to it.
    void setTypingArea(const Rect& box, float cursorX);
    // Phones and tablets: typing brings up a keyboard over the screen.
    [[nodiscard]] static bool hasScreenKeyboard();
    [[nodiscard]] bool screenKeyboardShown() const { return m_screenKeyboard; }
    // Where the mouse is over the game (virtual pixels), once it has moved there; and
    // whether its left button is held. Not touches (those are fingers).
    [[nodiscard]] std::optional<Vec2> mouse() const { return m_mouse; }
    [[nodiscard]] bool mouseDown() const { return m_mouseDown; }
    [[nodiscard]] bool touchUsed() const { return m_touchUsed; }

    // The game's screen now, in its own pixels: its resolution, or larger
    // on the longer side with expand. Changes when the window does (turning
    // a phone, resizing a window); screenChanges() counts the changes.
    [[nodiscard]] Vec2i screenSize() const { return m_virtual; }
    [[nodiscard]] int screenChanges() const { return m_screenChanges; }
    // Where the game is drawn in the window (its pixels) and at what scale.
    [[nodiscard]] const Rect& gameArea() const { return m_gameArea; }
    [[nodiscard]] float gameScale() const { return m_gameScale; }
    // Phones and tablets: how the device is held (desktops ignore it).
    void setOrientation(Orientation orientation);

    // Per-device settings that can change while playing.
    void setVsync(bool on);
    void setPresentation(Presentation presentation);
    // The same window for another game (the launcher hands it to each game it
    // starts): title, virtual resolution, presentation, vsync. The window keeps its size.
    void reconfigure(const WindowSettings& settings);
    // Drawing in window pixels, without the game's virtual resolution (the launcher's UI).
    void useWindowPixels();
    // Forgets keys, buttons and taps (switching between the launcher and a game).
    void clearInput();

    [[nodiscard]] SDL_Window* sdlWindow() const { return m_window; }
    [[nodiscard]] SDL_Renderer* sdlRenderer() const { return m_renderer; }
    // The classic renderer on the window's SDL renderer: the launcher's
    // pictures for Dear ImGui, whichever renderer draws the game.
    [[nodiscard]] SdlRenderer2D& sdlRenderer2D() { return *m_renderer2d; }

    // What draws the game: the GPU renderer, or the classic one.
    [[nodiscard]] render::IRenderer2D& renderer() { return *m_active; }
    [[nodiscard]] WindowRenderer& windowRenderer() { return *m_active; }
    // The GPU renderer when it draws the game, else null.
    [[nodiscard]] GpuRenderer2D* gpuRenderer() { return m_gpu.get(); }
    // Why the GPU renderer is not drawing (empty when it is, or was not asked for).
    [[nodiscard]] const std::string& gpuUnavailable() const { return m_gpuWhy; }
    // A frame reached the screen: after 30 of them the GPU renderer has
    // started well (its start file is removed).
    void frameShown();

    // Saves the current frame (call after drawing, before endFrame()) as PNG.
    [[nodiscard]] Status saveScreenshot(const std::filesystem::path& path);
    // The same for what Dear ImGui drew straight on the SDL renderer (the
    // launcher): with the GPU renderer that is not in the game's frame.
    [[nodiscard]] Status saveWindowScreenshot(const std::filesystem::path& path);

    [[nodiscard]] double secondsSinceStart() const;
    [[nodiscard]] std::string description() const; // video driver and renderer, for logs

private:
    SdlPlatform() = default;

    SDL_Window* m_window = nullptr;
    SDL_Renderer* m_renderer = nullptr;
    std::unique_ptr<SdlRenderer2D> m_renderer2d;
    SDL_GPUDevice* m_gpuDevice = nullptr;
    std::unique_ptr<GpuRenderer2D> m_gpu;
    WindowRenderer* m_active = nullptr;
    std::string m_gpuWhy;
    std::filesystem::path m_gpuStartFile; // while the GPU renderer has not shown 30 frames yet
    int m_framesShown = 0;
    void updatePad();

    KeyStates m_down{};
    KeyStates m_pressed{};
    std::vector<SDL_Gamepad*> m_pads;
    PadStates m_padDown{};
    PadStates m_padPressed{};
    std::map<std::uint64_t, Vec2> m_fingers; // by SDL finger id
    double m_lastPadUse = -1.0;
    double m_lastTouchUse = -1.0;
    std::vector<PadChange> m_padChanges;
    SDL_Haptic* m_haptic = nullptr; // the phone's vibrator (Android)
    bool m_hapticTried = false;
    void openHaptic();
    std::vector<Vec2> m_clicks;
    bool m_typing = false;
    std::string m_composing;
    bool m_screenKeyboard = false;
    TypedInput m_typed;
    std::vector<Vec2> m_taps;
    std::optional<Vec2> m_mouse;
    bool m_mouseDown = false;
    bool m_touchUsed = false;
    Vec2i m_virtual{320, 180};
    Vec2i m_base{320, 180};
    Presentation m_presentation = Presentation::IntegerScale;
    bool m_expand = false;
    bool m_presenting = false; // false while the launcher draws in window pixels
    std::optional<SafeInsets> m_safeOverride;
    Rect m_gameArea;
    float m_gameScale = 1.0f;
    float m_pointsPerInch = 0.0f;
    bool m_handheld = false;
    int m_screenChanges = 0;
    Rect m_lastSafe;
    Vec2i m_lastOutput;
    void applyPresentation();
    void startGpu(bool asked);
};

} // namespace px::platform
