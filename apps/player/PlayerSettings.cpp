#include "PlayerSettings.hpp"

#include <fstream>
#include <string>

namespace px::player {

PlayerSettings PlayerSettings::load(const std::filesystem::path& file) {
    PlayerSettings s;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        if (key == "vsync") {
            s.vsync = value != "off";
        } else if (key == "frameLimit") {
            if (value == "30" || value == "60" || value == "120") s.frameLimit = std::stoi(value);
        } else if (key == "batterySaver") {
            s.batterySaver = value == "on" ? BatterySaver::On : value == "off" ? BatterySaver::Off : BatterySaver::Auto;
        } else if (key == "renderer") {
            s.renderer = value == "gpu" ? RendererSetting::Gpu : value == "classic" ? RendererSetting::Classic : RendererSetting::Auto;
        } else if (key == "scaling") {
            s.scaling = value == "pixel" ? Scaling::PixelPerfect : value == "fit" ? Scaling::Fit : Scaling::GameDefault;
        } else if (key == "showFps") {
            s.showFps = value == "on";
        } else if (key == "volume" || key == "musicVolume" || key == "effectsVolume") {
            int percent = -1;
            try {
                percent = std::stoi(value);
            } catch (...) {
            }
            if (percent >= 0 && percent <= 100) {
                (key == "volume" ? s.volume : key == "musicVolume" ? s.musicVolume : s.effectsVolume) = percent / 10 * 10;
            }
        } else if (key == "stick") {
            s.stick = value == "fixed" ? StickMode::Fixed : value == "dpad" ? StickMode::DPad : StickMode::Floating;
        } else if (key == "controlSize") {
            s.controlSize = value == "small" ? ControlSize::Small : value == "large" ? ControlSize::Large : ControlSize::Medium;
        } else if (key == "textSize") {
            s.textSize = value == "large" ? TextSize::Large : value == "largest" ? TextSize::Largest : TextSize::Normal;
        } else if (key == "vibration") {
            s.vibration = value != "off";
        } else if (key == "screenShake") {
            s.screenShake = value == "off" ? ScreenShake::Off : value == "less" ? ScreenShake::Less : ScreenShake::On;
        } else if (key == "screenEffects") {
            s.screenEffects = value != "off";
        } else if (key == "touch") {
            s.touch = value == "on" ? TouchMode::On : value == "off" ? TouchMode::Off : TouchMode::Auto;
        }
    }
    return s;
}

bool PlayerSettings::save(const std::filesystem::path& file) const {
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    out << "vsync=" << (vsync ? "on" : "off") << "\n"
        << "frameLimit=" << frameLimit << "\n"
        << "batterySaver="
        << (batterySaver == BatterySaver::On    ? "on"
            : batterySaver == BatterySaver::Off ? "off"
                                                : "auto")
        << "\n"
        << "renderer="
        << (renderer == RendererSetting::Gpu       ? "gpu"
            : renderer == RendererSetting::Classic ? "classic"
                                                   : "auto")
        << "\n"
        << "scaling="
        << (scaling == Scaling::PixelPerfect ? "pixel"
            : scaling == Scaling::Fit        ? "fit"
                                             : "game")
        << "\n"
        << "showFps=" << (showFps ? "on" : "off") << "\n"
        << "touch="
        << (touch == TouchMode::On    ? "on"
            : touch == TouchMode::Off ? "off"
                                      : "auto")
        << "\n"
        << "stick="
        << (stick == StickMode::Fixed  ? "fixed"
            : stick == StickMode::DPad ? "dpad"
                                       : "floating")
        << "\n"
        << "controlSize="
        << (controlSize == ControlSize::Small   ? "small"
            : controlSize == ControlSize::Large ? "large"
                                                : "medium")
        << "\n"
        << "textSize="
        << (textSize == TextSize::Large     ? "large"
            : textSize == TextSize::Largest ? "largest"
                                            : "normal")
        << "\n"
        << "vibration=" << (vibration ? "on" : "off") << "\n"
        << "screenShake="
        << (screenShake == ScreenShake::Off    ? "off"
            : screenShake == ScreenShake::Less ? "less"
                                               : "on")
        << "\n"
        << "screenEffects=" << (screenEffects ? "on" : "off") << "\n"
        << "volume=" << volume << "\n"
        << "musicVolume=" << musicVolume << "\n"
        << "effectsVolume=" << effectsVolume << "\n";
    return static_cast<bool>(out);
}

} // namespace px::player
