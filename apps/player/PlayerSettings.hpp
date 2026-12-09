#pragma once

#include <filesystem>
#include <string>

// Settings that belong to a device, not a game (docs/input-devices.md#settings):
// remembered between runs in the user's preferences folder.
namespace px::player {

enum class Scaling { GameDefault, PixelPerfect, Fit };
enum class TouchMode { Auto, On, Off }; // Auto: shown after the screen is first touched, hidden while a gamepad is used
enum class StickMode { Floating, Fixed, DPad }; // how the touch controls move the player
enum class ControlSize { Small, Medium, Large };
enum class TextSize { Normal, Large, Largest }; // the player's text and menus (docs/input-devices.md#text-size)
// Auto: on when the device runs on its battery with 20% or less left (docs/performance.md#battery-saver).
enum class BatterySaver { Auto, On, Off };
// Which renderer draws games (docs/gpu-renderer.md); used at the next start.
enum class RendererSetting { Auto, Gpu, Classic };

enum class ScreenShake { On, Less, Off };

struct PlayerSettings {
    bool vsync = true;
    int frameLimit = 0; // frames per second; 0: no limit (vsync still applies)
    BatterySaver batterySaver = BatterySaver::Auto; // at most 30 frames a second while it is on
    RendererSetting renderer = RendererSetting::Auto;
    Scaling scaling = Scaling::GameDefault;
    bool showFps = false;
    TouchMode touch = TouchMode::Auto;
    StickMode stick = StickMode::Floating;
    ControlSize controlSize = ControlSize::Medium;
    TextSize textSize = TextSize::Normal;
    bool vibration = true; // games' vibrations and a tap when a touch button is pressed
    // Games' camera shakes (docs/cameras.md#shake): as they are, half as
    // strong, or none (some players feel sick from it).
    ScreenShake screenShake = ScreenShake::On;
    // Games' screen effects (glow, blur, colours, old screens:
    // docs/screen-effects.md); off draws games plain (some players find
    // blur or wobble hard to look at, and slow phones run faster).
    bool screenEffects = true;
    // Sound, in percent (steps of 10).
    int volume = 80;
    int musicVolume = 100;
    int effectsVolume = 100;

    // "key=value" lines; unknown keys and bad values are ignored.
    [[nodiscard]] static PlayerSettings load(const std::filesystem::path& file);
    bool save(const std::filesystem::path& file) const;
};

} // namespace px::player
