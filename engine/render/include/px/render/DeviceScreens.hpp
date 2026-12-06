#pragma once

#include "px/core/Math.hpp"
#include "px/render/Presentation.hpp"

#include <span>
#include <string_view>

// Phones, tablets and computers to preview a game on (docs/studio.md#phone-and-tablet-previews,
// px-player --device): their screens in real pixels, how dense they are, and
// the parts a game keeps clear of (a notch or camera hole, rounded corners, the
// home bar).
namespace px::render {

struct ScreenInsets {
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
};

struct DeviceScreen {
    std::string_view id;   // for --device ("iphone-14-pro")
    std::string_view name; // shown in Studio ("iPhone 14 Pro")
    ScreenKind kind = ScreenKind::Phone;
    Vec2i pixels;          // held upright (computers: as they stand)
    float pixelsPerInch = 96.0f;
    float displayScale = 1.0f;  // screen pixels per point
    ScreenInsets upright;       // the safe area's insets held upright, in pixels
    ScreenInsets sideways;      // held sideways (turned to the left: the top edge on the left)
    float cornerRadius = 0.0f;  // pixels
    Rect cutout{};              // the notch, island or camera hole held upright (pixels; empty: none)
};

[[nodiscard]] std::span<const DeviceScreen> deviceScreens();
[[nodiscard]] const DeviceScreen* findDeviceScreen(std::string_view id);

// A device held one way.
struct DeviceView {
    Vec2i pixels;
    Rect safe;    // the safe area (pixels)
    Rect cutout;  // empty when none
    [[nodiscard]] float pixelsPerMm(const DeviceScreen& d) const { return d.pixelsPerInch / 25.4f; }
};
// Phones and tablets can be held either way; computers only as they stand.
[[nodiscard]] DeviceView deviceView(const DeviceScreen& device, bool sideways);

} // namespace px::render
